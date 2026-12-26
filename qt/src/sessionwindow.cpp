#include "sessionwindow.h"

#include "preferencesdocument.h"
#include "sshsessionpage.h"
#include "sshworkspace.h"
#include "sessionmanager.h"
#include "fileaccesslabel.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#ifdef REMMINA_HAVE_KIO
#include "sftpsessionpage.h"
#include "sshdirectorypreview.h"
#endif
#ifdef REMMINA_HAVE_VNC
#include "vncsessionpage.h"
#endif
#ifdef REMMINA_HAVE_RDP
#include "rdpsessionpage.h"
#endif

#include "workspaceicons.h"
#include "sessionpalette.h"
#include <QClipboard>
#include "workspacechrome.h"
#include <QAbstractButton>
#include <QAction>
#include <QApplication>
#include <QCloseEvent>
#include <QContextMenuEvent>
#include <QFileDialog>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QVBoxLayout>
#include <QHash>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QMouseEvent>
#include <QMessageBox>
#include <QPointer>
#include <QStatusBar>
#include <QResizeEvent>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>
#include <QToolBar>
#include <QToolButton>
#include <QSettings>
#include <QCheckBox>
#include <QShortcut>
#include <QScopedValueRollback>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTableView>

using WorkspaceIcons::Glyph;

namespace {
#ifdef REMMINA_HAVE_KIO
// Use the effective grant on this tab. The global preference alone cannot
// tell us whether a grant was revoked or replaced with a narrower scope.
QString fileAccessLabel(const SftpSessionPage *files)
{
    const auto local = files->agentLocalScope();
    return FileAccessLabel{.granted = files->agentFileAccessAllowed(),
                           .automatic = files->hasGlobalAiAccess(),
                           .local = !local.isEmpty(),
                           .remoteRoot = files->agentFileScope() == QStringLiteral("/"),
                           .localRoot = local == QStringLiteral("/")}.text();
}
#endif

// Retain QTabWidget's native ordering, accessibility, close signals and drag
// machinery. Only customize the paint of its existing close controls.
class WorkspaceTabs final : public QTabWidget {
public:
    explicit WorkspaceTabs(QWidget *parent) : QTabWidget(parent)
    {
        tabBar()->setExpanding(false);
        tabBar()->setDrawBase(false);
        tabBar()->setStyleSheet(QStringLiteral(
            "QTabBar { background: palette(alternate-base); }"
            "QTabBar::tab { background: transparent; padding: 8px 11px;"
            " margin: 3px 2px 0px 2px; border: 0px; border-top-left-radius: 7px;"
            " border-top-right-radius: 7px; border-bottom: 2px solid transparent; }"
            "QTabBar::tab:hover { background: palette(window); }"
            "QTabBar::tab:selected { background: palette(base); border-bottom-color: palette(highlight); }"));
    }

protected:
    void tabInserted(int index) override
    {
        QTabWidget::tabInserted(index);
        for (auto side : {QTabBar::LeftSide, QTabBar::RightSide}) {
            if (auto *button = tabBar()->tabButton(index, side)) {
                button->setAccessibleName(tr("关闭标签页"));
                button->installEventFilter(this);
            }
        }
    }

    bool eventFilter(QObject *watched, QEvent *event) override
    {
        auto *button = qobject_cast<QAbstractButton *>(watched);
        if (!button || event->type() != QEvent::Paint || button->parentWidget() != tabBar())
            return QTabWidget::eventFilter(watched, event);
        QPainter p(button);
        p.setRenderHint(QPainter::Antialiasing);
        if (button->underMouse() || button->hasFocus()) {
            auto tint = button->palette().color(QPalette::Text);
            tint.setAlpha(32);
            p.setPen(Qt::NoPen);
            p.setBrush(tint);
            p.drawRoundedRect(button->rect(), 5, 5);
        }
        WorkspaceIcons::draw(p, button->rect(), Glyph::Close, button->palette().color(QPalette::Text));
        return true;
    }
};

class WorkspaceBar final : public QToolBar {
public:
    using QToolBar::QToolBar;
    void adapt(int width)
    {
        const bool narrow = width < qMax(960, fontMetrics().height() * 54);
        for (auto *action : actions()) {
            auto *button = qobject_cast<QToolButton *>(widgetForAction(action));
            if (!button || button->objectName() == QStringLiteral("sessionMore")) continue;
            const auto key = action->objectName();
            const bool status = key == QStringLiteral("sessionInputStatus") ||
                                key == QStringLiteral("allowAgentFileTransfer") ||
                                key == QStringLiteral("splitFileGrantStatus");
            const auto mode = narrow && !status
                ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon;
            if (button->toolButtonStyle() != mode) button->setToolButtonStyle(mode);
        }
    }
protected:
    void resizeEvent(QResizeEvent *event) override
    {
        adapt(event->size().width());
        QToolBar::resizeEvent(event);
    }
};

bool roomForColumns(const QSplitter *splitter)
{
    return splitter->width() >= qMax(920, splitter->fontMetrics().height() * 48);
}

QString splitRatioKey(bool columns)
{
    return columns ? QStringLiteral("frontend/splitColumnShare") : QStringLiteral("frontend/splitRowShare");
}

QList<SessionWindow *> &allSessionWindows()
{
    static QList<SessionWindow *> windows;
    return windows;
}

QString compact(const QJsonObject &obj)
{
    return QString::fromUtf8(QJsonDocument(obj).toJson(QJsonDocument::Compact));
}
QHash<QString, QPointer<SessionWindow>> &sessionWindows()
{
    static QHash<QString, QPointer<SessionWindow>> windows;
    return windows;
}

#ifdef REMMINA_HAVE_KIO
bool sameFileDestination(const RemminaProfile &a, const RemminaProfile &b)
{
    // An empty path alone is never an identity (quick connections). A saved
    // profile may also have been edited since the other tab was opened.
    auto ftp = [](const RemminaProfile &profile) {
        return profile.protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0;
    };
    return !a.server.trimmed().isEmpty() && a.server == b.server && a.username == b.username
        && a.filePath == b.filePath && ftp(a) == ftp(b) && a.sshAuth == b.sshAuth
        && a.sshPrivateKey == b.sshPrivateKey && a.sshCertFile == b.sshCertFile
        && a.proxy == b.proxy && a.sshProxyCommand == b.sshProxyCommand && a.sshTunnelEnabled == b.sshTunnelEnabled
        && a.sshStrictHostKeyCheck == b.sshStrictHostKeyCheck;
}
#endif
}

QString SessionWindow::registryKeyFor(const RemminaProfile &profile, int tabMode)
{
    switch (tabMode) {
    case 0: return QStringLiteral("group:") + profile.group;
    case 1: return QStringLiteral("protocol:") + profile.protocol.toUpper();
    case 2: return QStringLiteral("all");
    default: return {};
    }
}
SessionWindow *SessionWindow::windowForProfile(const RemminaProfile &profile)
{
    PreferencesDocument preferences;
    preferences.load();
    const QString key = registryKeyFor(profile, preferences.integerValue(QStringLiteral("tab_mode"), 0));
    SessionWindow *window = key.isEmpty() ? nullptr : sessionWindows().value(key);
    if (!window) {
        window = new SessionWindow(key);
        if (!key.isEmpty()) sessionWindows().insert(key, window);
    }
    return window;
}

void SessionWindow::openSshSession(const RemminaProfile &profile)
{
    auto *window = windowForProfile(profile);
    attachTab(window->addSshSession(profile));
}

#ifdef REMMINA_HAVE_KIO
void SessionWindow::openSftpSession(const RemminaProfile &profile)
{
    RemminaProfile routed = profile;
    routed.protocol = profile.protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("FTP") : QStringLiteral("SFTP");
    attachTab(windowForProfile(routed)->addSftpSession(profile));
}
#else
void SessionWindow::openSftpSession(const RemminaProfile &) {}
#endif

#ifdef REMMINA_HAVE_VNC
void SessionWindow::openVncSession(const RemminaProfile &profile)
{
    attachTab(windowForProfile(profile)->addVncSession(profile));
}
#else
void SessionWindow::openVncSession(const RemminaProfile &) {}
#endif

#ifdef REMMINA_HAVE_RDP
void SessionWindow::openRdpSession(const RemminaProfile &profile)
{
    attachTab(windowForProfile(profile)->addRdpSession(profile));
}
#else
void SessionWindow::openRdpSession(const RemminaProfile &) {}
#endif

int SessionWindow::agentSessionCount()
{
    int count = 0;
    for (const auto *window : allSessionWindows())
        for (const auto &tab : window->m_remoteTabs)
            if (tab.agentOrigin || tab.userConfirmed) ++count;
    return count;
}

QString SessionWindow::existingFileTab(const RemminaProfile &profile, bool *agentOrigin)
{
#ifdef REMMINA_HAVE_KIO
    // Reopening a profile must not replace a narrower grant or undo a revocation.
    for (const auto *window : allSessionWindows()) {
        for (int i = 0; i < window->m_tabs->count(); ++i) {
            auto *files = qobject_cast<SftpSessionPage *>(window->tabPage(i));
            if (!files || !sameFileDestination(files->profile(), profile)) continue;
            const auto tab = window->m_remoteTabs.constFind(files);
            if (tab == window->m_remoteTabs.cend()) continue;
            *agentOrigin = tab->agentOrigin;
            return tab->id;
        }
    }
#else
    Q_UNUSED(profile)
    Q_UNUSED(agentOrigin)
#endif
    return {};
}

QString SessionWindow::openRequestedTab(const RemminaProfile &profile, bool userConfirmed)
{
    const auto protocol = profile.protocol.toUpper();
    auto *window = windowForProfile(profile);
    QString id;
    if (userConfirmed && protocol == QStringLiteral("SSH"))
        id = window->addSshSession(profile, {}, {}, {}, true, true);
#ifdef REMMINA_HAVE_KIO
    else if (protocol == QStringLiteral("SFTP") || protocol == QStringLiteral("FTP"))
        id = window->addSftpSession(profile, true, {}, !userConfirmed);
#endif
#ifdef REMMINA_HAVE_RDP
    else if (protocol == QStringLiteral("RDP")) id = window->addRdpSession(profile, !userConfirmed);
#endif
#ifdef REMMINA_HAVE_VNC
    else if (protocol == QStringLiteral("VNC")) id = window->addVncSession(profile, !userConfirmed);
#endif
    if (userConfirmed && !id.isEmpty()) {
        QWidget *page = nullptr;
        if (findTab(id, &page) == window) window->m_remoteTabs[page].userConfirmed = true;
    }
    return id;
}

QString SessionWindow::openAgentSshSession(const RemminaProfile &profile, const QStringList &arguments,
                                           const QStringList &environment, const QString &executable)
{
    // Background requests do not steal focus. session_open attaches this same
    // terminal before returning its ID, with no second SSH connection.
    return windowForProfile(profile)->addSshSession(profile, arguments, environment, executable, false);
}

void SessionWindow::applyGlobalAiAccess(bool enabled)
{
#ifdef REMMINA_HAVE_KIO
    for (auto *window : allSessionWindows()) {
        for (auto *page : window->m_remoteTabs.keys()) {
            if (auto *files = qobject_cast<SftpSessionPage *>(page))
                files->setGlobalAiAccess(enabled);
        }
        window->updateWorkspace();
    }
#else
    Q_UNUSED(enabled)
#endif
}

QStringList SessionWindow::agentTabs()
{
    QStringList result;
    for (qsizetype w = 0; w < allSessionWindows().size(); ++w) {
        const auto *window = allSessionWindows().at(w);
        for (int i = 0; i < window->m_tabs->count(); ++i) {
            QWidget *page = window->tabPage(i);
            const auto state = window->m_remoteTabs.constFind(page);
            if (state == window->m_remoteTabs.cend()) continue;
            const auto *ssh = qobject_cast<SshSessionPage *>(page);
            QJsonObject row{
                {QStringLiteral("tab_id"), state->id},
                {QStringLiteral("window_id"), window->m_windowId},
                {QStringLiteral("protocol"), state->protocol},
                {QStringLiteral("title"), state->title},
                {QStringLiteral("window_index"), static_cast<int>(w)},
                {QStringLiteral("tab_index"), i},
                {QStringLiteral("selected"), window->m_tabs->currentIndex() == i},
                {QStringLiteral("active"), window->isActiveWindow() && window->activePaneIndex() == i},
                {QStringLiteral("visible"), window->isVisible()},
                {QStringLiteral("agent_active"), !state->active.isEmpty()},
                {QStringLiteral("origin"), state->agentOrigin ? QStringLiteral("mcp") : QStringLiteral("gui")},
            };
            if (state->userConfirmed) row.insert(QStringLiteral("user_confirmed"), true);
            if (ssh) {
                row.insert(QStringLiteral("session_id"), ssh->agentSessionId());
                row.insert(QStringLiteral("input_owner"), ssh->inputOwner());
                row.insert(QStringLiteral("running"), ssh->agentSessionRunning());
            }
#ifdef REMMINA_HAVE_KIO
            if (const auto *files = qobject_cast<SftpSessionPage *>(page)) {
                if (state->agentOrigin || state->userConfirmed)
                    row.insert(QStringLiteral("file_session_ready"), files->agentSessionReady());
                row.insert(QStringLiteral("file_agent_global"), files->hasGlobalAiAccess());
                row.insert(QStringLiteral("file_agent_allowed"), files->agentFileAccessAllowed());
                row.insert(QStringLiteral("file_agent_local_allowed"), !files->agentLocalScope().isEmpty());
                if (files->agentFileAccessAllowed()) {
                    row.insert(QStringLiteral("file_agent_remote_root"), files->agentFileScope());
                    if (!files->agentLocalScope().isEmpty())
                        row.insert(QStringLiteral("file_agent_local_root"), files->agentLocalScope());
                }
            }
#endif
            result << compact(row);
        }
    }
    return result;
}

SessionWindow *SessionWindow::findTab(const QString &id, QWidget **pageOut)
{
    if (pageOut) *pageOut = nullptr;
    if (id.isEmpty()) return nullptr;
    for (auto *window : allSessionWindows()) {
        for (int i = 0; i < window->m_tabs->count(); ++i) {
            auto *page = window->tabPage(i);
            const auto state = window->m_remoteTabs.constFind(page);
            if (state == window->m_remoteTabs.cend() || state->id != id) continue;
            if (pageOut) *pageOut = page;
            return window;
        }
    }
    return nullptr;
}

bool SessionWindow::attachTab(const QString &id)
{
    QWidget *page = nullptr;
    auto *window = findTab(id, &page);
    if (!window) return false;
    window->m_tabs->setCurrentIndex(window->tabIndex(page));
    if (page == window->m_splitTerminal) window->focusSplitPane(false);
    if (window->isMinimized() || !window->isVisible()) window->showNormal();
    window->raise();
    window->activateWindow();
    return true;
}

bool SessionWindow::revokeTabFileAccess(const QString &id)
{
#ifdef REMMINA_HAVE_KIO
    QWidget *page = nullptr;
    auto *window = findTab(id, &page);
    auto *files = qobject_cast<SftpSessionPage *>(page);
    if (!window || !files || !files->agentFileAccessAllowed()) return false;
    if (!files->setAgentFileAccess(false)) return false;
    window->updateWorkspace();
    return true;
#else
    Q_UNUSED(id)
    return false;
#endif
}

bool SessionWindow::closeTabById(const QString &id)
{
    QWidget *page = nullptr;
    auto *window = findTab(id, &page);
    if (!window) return false;
#ifdef REMMINA_HAVE_KIO
    if (auto *files = qobject_cast<SftpSessionPage *>(page); files && files->hasTextEditors())
        return false;
#endif
    window->closeTab(window->tabIndex(page));
    return true;
}

QString SessionWindow::agentFileTabOperation(const QString &id, const QString &operation, const QString &argumentsJson)
{
    auto error = [](const QString &reason, const QString &code) {
        return compact({{QStringLiteral("ok"), false}, {QStringLiteral("error"), reason},
                        {QStringLiteral("reason_code"), code}});
    };
#ifdef REMMINA_HAVE_KIO
    QWidget *page = nullptr;
    auto *window = findTab(id, &page);
    if (!window) return error(QStringLiteral("Tab not found; call tab_list again"), QStringLiteral("tab_not_found"));
    auto *files = qobject_cast<SftpSessionPage *>(page);
    if (!files) return error(QStringLiteral("Tab is not an FTP/SFTP file browser"), QStringLiteral("not_file_tab"));
    if (!files->agentFileAccessAllowed())
        return error(QStringLiteral("File access is off. Ask the user to open File → Allow AI file transfers… in this tab and confirm both directories once."), QStringLiteral("file_access_off"));
    if (window->m_remoteTabs.value(page).userConfirmed && !files->agentSessionReady())
        return error(QStringLiteral("Wait for the user to log in and for the first directory listing."),
                     QStringLiteral("file_session_not_ready"));
    if (argumentsJson.size() > 262144) return error(QStringLiteral("File operation arguments are too large"), QStringLiteral("invalid_arguments"));
    const auto doc = QJsonDocument::fromJson(argumentsJson.toUtf8());
    if (!doc.isObject()) return error(QStringLiteral("Invalid file operation arguments"), QStringLiteral("invalid_arguments"));
    return compact(files->agentFileOperation(operation, doc.object()));
#else
    Q_UNUSED(id)
    Q_UNUSED(operation)
    Q_UNUSED(argumentsJson)
    return error(QStringLiteral("Native FTP/SFTP unavailable in this build"), QStringLiteral("file_tabs_unsupported"));
#endif
}

void SessionWindow::registerRemoteTab(QWidget *page, const QString &protocol, bool agentOrigin, QString id)
{
    const int index = tabIndex(page);
    if (index < 0) return;
    if (id.isEmpty()) id = QStringLiteral("tab-") + QUuid::createUuid().toString(QUuid::Id128);
    m_remoteTabs.insert(page, {std::move(id), protocol, m_tabs->tabText(index), {}, 0, {}, agentOrigin});
}

void SessionWindow::setTabActivity(QWidget *page, const QString &token, bool active)
{
    auto state = m_remoteTabs.find(page);
    if (state == m_remoteTabs.end()) return;
    if (active) state->active.insert(token);
    else state->active.remove(token);
    updateTabBadge(page);
}

void SessionWindow::pulseTabActivity(QWidget *page)
{
    auto state = m_remoteTabs.find(page);
    if (state == m_remoteTabs.end()) return;
    const auto serial = ++state->activitySerial;
    setTabActivity(page, QStringLiteral("ssh-activity"), true);
    QTimer::singleShot(2400, this, [this, guarded = QPointer<QWidget>(page), serial] {
        auto *page = guarded.data();
        if (!page) return;
        auto state = m_remoteTabs.find(page);
        if (state != m_remoteTabs.end() && state->activitySerial == serial)
            setTabActivity(page, QStringLiteral("ssh-activity"), false);
    });
}

void SessionWindow::updateTabBadge(QWidget *page)
{
    const int index = tabIndex(page);
    const auto state = m_remoteTabs.constFind(page);
    if (index < 0 || state == m_remoteTabs.cend()) return;
    const bool active = !state->active.isEmpty();
    const QString label = active ? tr("[AI] %1").arg(state->title) : state->title;
    if (m_tabs->tabText(index) != label) m_tabs->setTabText(index, label);
    m_tabs->tabBar()->setAccessibleTabName(index,
        active ? tr("%1 · AI 正在操作").arg(state->title) : state->title);
}

QStringList SessionWindow::agentSshSessions()
{
    QStringList result;
    for (const auto &entry : SessionManager::instance().all()) {
        auto *window = entry.window.data();
        auto *page = entry.page.data();
        if (!window || !page) continue;
        const int index = window->tabIndex(page);
        if (index < 0) continue;
        const bool active = window->isActiveWindow() && window->activePaneIndex() == index;
        const QString state = page->agentSessionRunning()
            ? (active ? QStringLiteral("active") : QStringLiteral("background"))
            : QStringLiteral("ended");
        auto field = [](QString value) {
            value.replace(QLatin1Char('\t'), QLatin1Char(' '));
            value.replace(QLatin1Char('\n'), QLatin1Char(' '));
            value.replace(QLatin1Char('\r'), QLatin1Char(' '));
            return value;
        };
        result << QStringLiteral("%1\t%2\t%3\t%4\t%5\t%6\t%7")
            .arg(page->agentSessionId(), field(page->profile().name), field(page->displayName()), state,
                 page->agentOrigin() ? QStringLiteral("mcp") : QStringLiteral("gui"),
                 page->inputOwner(), window->isVisible() ? QStringLiteral("visible") : QStringLiteral("hidden"));
    }
    result.sort();
    return result;
}

QString SessionWindow::agentSshVisibleText(const QString &id)
{
    const auto entry = SessionManager::instance().find(id);
    if (!entry.page) return {};
    if (entry.window) entry.window->pulseTabActivity(entry.page);
    return entry.page->visibleTerminalText();
}

bool SessionWindow::agentSshSendText(const QString &id, const QString &text)
{
    const auto entry = SessionManager::instance().find(id);
    const bool accepted = entry.page && entry.page->sendAgentText(text);
    if (accepted && entry.window) entry.window->pulseTabActivity(entry.page);
    return accepted;
}

bool SessionWindow::agentSshSendKey(const QString &id, const QString &key)
{
    const auto entry = SessionManager::instance().find(id);
    const bool accepted = entry.page && entry.page->sendAgentKey(key);
    if (accepted && entry.window) entry.window->pulseTabActivity(entry.page);
    return accepted;
}

QString SessionWindow::agentSshRead(const QString &id, qint64 offset)
{
    const auto entry = SessionManager::instance().find(id);
    if (entry.window && entry.page) entry.window->pulseTabActivity(entry.page);
    const QJsonObject result = entry.page ? entry.page->agentOutputSince(offset)
        : QJsonObject{{QStringLiteral("error"), QStringLiteral("Session not found")}};
    return QString::fromUtf8(QJsonDocument(result).toJson(QJsonDocument::Compact));
}

bool SessionWindow::agentSshClose(const QString &id, bool userInitiated)
{
    const auto entry = SessionManager::instance().find(id);
    if (!entry.window || !entry.page) return false;
    // The user's takeover is authoritative, including against a remote close.
    if (!userInitiated && entry.page->inputOwner() == QStringLiteral("user")) return false;
    const int index = entry.window->m_tabs->indexOf(entry.page);
    if (index < 0) return false;
    entry.window->closeTab(index);
    return true;
}

bool SessionWindow::agentSshAttach(const QString &id)
{
    const auto entry = SessionManager::instance().find(id);
    if (!entry.window || !entry.page) return false;
    entry.window->m_tabs->setCurrentWidget(entry.page);
    if (entry.page == entry.window->m_splitTerminal) entry.window->focusSplitPane(false);
    entry.window->showNormal();
    entry.window->raise();
    entry.window->activateWindow();
    return true;
}

bool SessionWindow::agentSshControl(const QString &id, const QString &owner)
{
    const auto entry = SessionManager::instance().find(id);
    if (!entry.page) return false;
    entry.page->setInputOwner(owner);
    return true;
}

SessionWindow::SessionWindow(QString registryKey, QWidget *parent)
    : QMainWindow(parent),
      m_windowId(QStringLiteral("win-") + QUuid::createUuid().toString(QUuid::Id128)),
      m_registryKey(std::move(registryKey))
{
    setAttribute(Qt::WA_DeleteOnClose);
    allSessionWindows().append(this);
    setWindowIcon(qApp->windowIcon());
    resize(1100, 760);
    m_tabs = new WorkspaceTabs(this);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->tabBar()->installEventFilter(this);
    m_workspaceSplit = new QSplitter(Qt::Vertical, this);
    m_workspaceSplit->setObjectName(QStringLiteral("sessionWorkspaceSplit"));
    m_workspaceSplit->setChildrenCollapsible(false);
    m_workspaceSplit->setHandleWidth(qMax(5, m_workspaceSplit->handleWidth()));
    m_workspaceSplit->addWidget(m_tabs);
    connect(m_workspaceSplit, &QSplitter::splitterMoved, this, [this] {
        if (!m_changingSplit) rememberSplitLayout();
    });
    m_workspaceSplit->installEventFilter(this);
    setCentralWidget(m_workspaceSplit);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget *, QWidget *now) {
        if (!m_splitFiles || !now || m_changingSplit) return;
        const bool atFiles = now == m_splitFiles || m_splitFiles->isAncestorOf(now);
        const bool atTerminal = now == m_splitTerminal || m_splitTerminal->isAncestorOf(now);
        if ((!atFiles && !atTerminal) || atFiles == m_filesFocused) return;
        m_filesFocused = atFiles;
        statusBar()->clearMessage();
        updateWindowTitle();
    });
    setupMenus();

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &SessionWindow::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        if (m_splitFiles && m_tabs->currentWidget() != m_splitTerminal) endSplit();
        statusBar()->clearMessage();
        updateWindowTitle();
        if (auto *page = currentSshPage())
            QTimer::singleShot(0, this, [this, guarded = QPointer<SshSessionPage>(page)] {
                if (guarded && guarded == currentSshPage()) guarded->focusTerminal();
            });
    });
    connect(this, &QObject::destroyed, [this, key = m_registryKey] {
        allSessionWindows().removeAll(this);
        if (!key.isEmpty() && (sessionWindows().value(key).isNull() || sessionWindows().value(key) == this))
            sessionWindows().remove(key);
    });
    updateWindowTitle();
}

bool SessionWindow::eventFilter(QObject *watched, QEvent *event)
{
    if (watched == m_workspaceSplit && event->type() == QEvent::Resize &&
        m_splitFiles && m_sideBySide && !m_changingSplit) {
        // Keep the preferred orientation, but never force a 300px-wide file
        // browser on a small display. Reflow when there is room again.
        const bool available = roomForColumns(m_workspaceSplit);
        m_sideBySide->setEnabled(available);
        if ((m_workspaceSplit->orientation() == Qt::Horizontal) != (available && m_sideBySide->isChecked())) {
            const QScopedValueRollback<bool> changing(m_changingSplit, true);
            applySplitLayout();
        }
    }
    if (m_tabs && watched == m_tabs->tabBar()) {
        if (event->type() == QEvent::MouseButtonRelease) {
            const auto *mouse = static_cast<QMouseEvent *>(event);
            if (mouse->button() == Qt::MiddleButton) {
                const int index = m_tabs->tabBar()->tabAt(mouse->position().toPoint());
                if (index >= 0) {
                    closeTab(index);
                    return true;
                }
            }
        } else if (event->type() == QEvent::ContextMenu) {
            const auto *context = static_cast<QContextMenuEvent *>(event);
            const int index = m_tabs->tabBar()->tabAt(context->pos());
            if (index >= 0) {
                m_tabs->setCurrentIndex(index);
                QMenu menu(this);
                auto *duplicate = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-duplicate")),
                                                 tr("克隆会话"));
                connect(duplicate, &QAction::triggered, this, &SessionWindow::cloneCurrentSession);
                menu.addSeparator();
                auto *close = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-close")),
                                             tr("关闭标签页"));
                connect(close, &QAction::triggered, this, [this, index] { closeTab(index); });
                menu.exec(context->globalPos());
                return true;
            }
        }
    }
    return QMainWindow::eventFilter(watched, event);
}

QString SessionWindow::addSshSession(const RemminaProfile &profile, QStringList arguments,
                                     QStringList environment, QString executable, bool select, bool requestedByAgent)
{
    auto *page = new SshSessionPage(profile, m_tabs, std::move(arguments), std::move(environment),
                                    std::move(executable), requestedByAgent);
    connect(page->workspace(), &SshWorkspace::panelsChanged, this, [this, page] {
        if (m_tabs->currentWidget() == page) updateWorkspace();
    });
    const QString id = page->agentSessionId();
    SessionManager::instance().add(id, this, page);
    connect(page, &QObject::destroyed, [id] { SessionManager::instance().remove(id); });
    const int index = m_tabs->addTab(page, WorkspaceIcons::icon(Glyph::Terminal),
                                     page->displayName());
    registerRemoteTab(page, QStringLiteral("SSH"), page->agentOrigin(), id);
    if (page->agentOrigin()) pulseTabActivity(page);
    if (select) m_tabs->setCurrentIndex(index);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &SshSessionPage::displayTitleChanged, this,
            [this, page](const QString &title) {
        const int tab = tabIndex(page);
        if (tab >= 0)
            m_tabs->setTabToolTip(tab, title);
        if (page == currentSshPage())
            updateWindowTitle();
    });
    connect(page, &SshSessionPage::statusChanged, this,
            [this, page](const QString &status) {
        if (page == currentSshPage()) {
            statusBar()->showMessage(status, 5000);
            updateWorkspace();
        }
    });
    connect(page, &SshSessionPage::duplicateRequested, this,
            [this](const RemminaProfile &requested) { addSshSession(requested); });
#ifdef REMMINA_HAVE_KIO
    connect(page, &SshSessionPage::sftpRequested, this,
            [this, page](const RemminaProfile &requested) {
        if (page != currentSshPage()) return;
        if (m_splitFiles) {
            focusSplitPane(true);
            return;
        }
        if (auto *files = matchingPage(page)) m_tabs->setCurrentWidget(files);
        else addSftpSession(requested, false, page->directorySourceId());
        rememberPair(page, currentSftpPage());
    });
#endif
    updateWindowTitle();
    return id;
}

#ifdef REMMINA_HAVE_KIO
QString SessionWindow::addSftpSession(const RemminaProfile &profile, bool allowDuplicate,
                                      const QString &directorySource, bool agentOrigin)
{
    if (!allowDuplicate) {
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto *existing = qobject_cast<SftpSessionPage *>(tabPage(i))) {
                if (sameFileDestination(existing->profile(), profile)) {
                    m_tabs->setCurrentIndex(i);
                    return m_remoteTabs.value(existing).id;
                }
            }
        }
    }
    auto *page = new SftpSessionPage(profile, m_tabs, agentOrigin);
    if (QSettings().value(QStringLiteral("ai/globalAccess"), false).toBool())
        page->setGlobalAiAccess(true);
    const int index = m_tabs->addTab(page, WorkspaceIcons::icon(Glyph::Files),
                                     page->displayName());
    registerRemoteTab(page, profile.protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("FTP") : QStringLiteral("SFTP"), page->agentOrigin());
    m_remoteTabs[page].directorySource = directorySource;
    m_tabs->setCurrentIndex(index);
    if (m_fileMenu) m_fileMenu->setEnabled(true);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &SftpSessionPage::agentFileActivityChanged, this,
            [this, page](const QString &token, bool active) { setTabActivity(page, token, active); });
    connect(page, &SftpSessionPage::statusChanged, this,
            [this, page](const QString &status) {
        if (page == currentSftpPage()) {
            statusBar()->showMessage(status);
            updateWorkspace();
        }
    });
    updateWindowTitle();
    return m_remoteTabs.value(page).id;
}
#else
QString SessionWindow::addSftpSession(const RemminaProfile &, bool, const QString &, bool) { return {}; }
#endif

#ifdef REMMINA_HAVE_VNC
QString SessionWindow::addVncSession(const RemminaProfile &profile, bool agentOrigin)
{
    auto *page = new VncSessionPage(profile, m_tabs, agentOrigin);
    const int index = m_tabs->addTab(page, WorkspaceIcons::icon(Glyph::Desktop),
                                     page->displayName());
    registerRemoteTab(page, QStringLiteral("VNC"), page->agentOrigin());
    m_tabs->setCurrentIndex(index);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &VncSessionPage::statusChanged, this, [this, page](const QString &status) {
        if (page == currentVncPage()) statusBar()->showMessage(status);
    });
    updateWindowTitle();
    return m_remoteTabs.value(page).id;
}
#else
QString SessionWindow::addVncSession(const RemminaProfile &, bool) { return {}; }
#endif

#ifdef REMMINA_HAVE_RDP
QString SessionWindow::addRdpSession(const RemminaProfile &profile, bool agentOrigin)
{
    auto *page = new RdpSessionPage(profile, m_tabs, agentOrigin);
    const int index = m_tabs->addTab(page, WorkspaceIcons::icon(Glyph::Desktop),
                                     page->displayName());
    registerRemoteTab(page, QStringLiteral("RDP"), page->agentOrigin());
    m_tabs->setCurrentIndex(index);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &RdpSessionPage::statusChanged, this, [this, page](const QString &status) {
        if (page == currentRdpPage()) statusBar()->showMessage(status);
    });
    updateWindowTitle();
    return m_remoteTabs.value(page).id;
}
#else
QString SessionWindow::addRdpSession(const RemminaProfile &, bool) { return {}; }
#endif

SshSessionPage *SessionWindow::currentSshPage() const
{
    if (m_filesFocused) return nullptr;
    return qobject_cast<SshSessionPage *>(m_tabs ? m_tabs->currentWidget() : nullptr);
}

SftpSessionPage *SessionWindow::currentSftpPage() const
{
#ifdef REMMINA_HAVE_KIO
    if (m_filesFocused) return qobject_cast<SftpSessionPage *>(m_splitFiles);
    return qobject_cast<SftpSessionPage *>(m_tabs ? m_tabs->currentWidget() : nullptr);
#else
    return nullptr;
#endif
}

VncSessionPage *SessionWindow::currentVncPage() const
{
#ifdef REMMINA_HAVE_VNC
    return qobject_cast<VncSessionPage *>(m_tabs ? m_tabs->currentWidget() : nullptr);
#else
    return nullptr;
#endif
}

RdpSessionPage *SessionWindow::currentRdpPage() const
{
#ifdef REMMINA_HAVE_RDP
    return qobject_cast<RdpSessionPage *>(m_tabs ? m_tabs->currentWidget() : nullptr);
#else
    return nullptr;
#endif
}

void SessionWindow::updateWindowTitle()
{
    updateWorkspace();
    if (auto *page = currentSshPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — FlpyLink"));
#ifdef REMMINA_HAVE_KIO
    } else if (auto *page = currentSftpPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — FlpyLink"));
#endif
#ifdef REMMINA_HAVE_VNC
    } else if (auto *page = currentVncPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — FlpyLink"));
#endif
#ifdef REMMINA_HAVE_RDP
    } else if (auto *page = currentRdpPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — FlpyLink"));
#endif
    } else {
        setWindowTitle(tr("FlpyLink 会话"));
    }
}
void SessionWindow::showPalette(const QList<QAction *> &localActions)
{
    if (!m_tabs->count() || findChild<QDialog *>(QStringLiteral("sessionPalette"))) return;
    const auto source = m_remoteTabs.value(tabPage(activePaneIndex())).id;
    QList<SessionPalette::Entry> entries;
    // Use stable tab IDs and the original labels, not the current index, raw
    // server URL, remote title escape sequences or the terminal transcript.
    for (int i = 0; i < m_tabs->count(); ++i) {
        auto *page = tabPage(i);
        const auto it = m_remoteTabs.constFind(page);
        if (it == m_remoteTabs.cend()) continue;
        QStringList detail{tr("标签 %1").arg(i + 1), it->protocol};
        if (it->id == source) detail << tr("当前");
        if (!it->active.isEmpty()) detail << tr("AI 正在操作");
        if (const auto *ssh = qobject_cast<const SshSessionPage *>(page)) {
            if (!ssh->agentSessionRunning()) detail << tr("已结束");
            detail << (ssh->inputOwner() == QStringLiteral("user") ? tr("手动控制") :
                       ssh->inputOwner() == QStringLiteral("mcp") ? tr("AI 控制") : tr("共享输入"));
        }
#ifdef REMMINA_HAVE_KIO
        if (const auto *files = qobject_cast<const SftpSessionPage *>(page))
            detail << fileAccessLabel(files);
#endif
        entries << SessionPalette::Entry{SessionPalette::Tab, m_tabs->tabIcon(i),
            it->title.simplified(), detail.join(QStringLiteral("  ·  ")), it->id, {}};
    }
    for (auto *action : localActions) {
        if (!action || !action->isEnabled() || !action->isVisible()) continue;
        if ((action == m_switchPane || action == m_splitAction) &&
            !m_splitFiles && !matchingPage(m_tabs->currentWidget())) continue;
        const QString key = action->shortcut().toString(QKeySequence::NativeText);
        QString label = action->text();
        if (action == m_splitAction && m_splitFiles) label = tr("退出同屏");
        if (action == m_sideBySide && action->isChecked()) label = tr("上下排列终端与文件");
        entries << SessionPalette::Entry{SessionPalette::Action,
            action->icon().isNull() ? WorkspaceIcons::icon(Glyph::Grid) : action->icon(),
            label, key.isEmpty() ? tr("操作") : tr("操作  ·  %1").arg(key), {}, action};
    }
    if (currentSshPage()) {
        // Copy-only recipes never run on selection. There is deliberately no
        // path to submit a command, even in a manually controlled terminal.
        auto add = [&entries](const QString &text, const QString &description) {
            entries << SessionPalette::Entry{SessionPalette::Copy, WorkspaceIcons::icon(Glyph::Copy),
                text, tr("复制命令  ·  %1").arg(description), text, {}};
        };
        add(QStringLiteral("pwd"), tr("当前位置"));
        add(QStringLiteral("ls -lah"), tr("列出目录和隐藏文件"));
        add(QStringLiteral("df -h ."), tr("当前分区剩余磁盘空间"));
        add(QStringLiteral("uptime"), tr("运行时间与系统负载"));
        add(QStringLiteral("git status --short"), tr("查看工作区改动"));
        add(QStringLiteral("git diff --stat"), tr("汇总文件修改量"));
    }
    auto *palette = new SessionPalette(std::move(entries), this);
    palette->setAttribute(Qt::WA_DeleteOnClose);
    connect(palette, &QDialog::accepted, this, [this, palette, source] {
        const auto *entry = palette->current();
        if (!entry) return;
        if (entry->kind == SessionPalette::Tab) {
            QWidget *page = nullptr;
            if (findTab(entry->value, &page) != this) {
                statusBar()->showMessage(tr("该标签已关闭"), 3500);
                return;
            }
            if (page == m_splitFiles || page == m_splitTerminal) focusSplitPane(page == m_splitFiles);
            else m_tabs->setCurrentIndex(tabIndex(page));
        } else if (entry->kind == SessionPalette::Copy) {
            QApplication::clipboard()->setText(entry->value);
            statusBar()->showMessage(tr("命令已复制，未发送到终端"), 3500);
        } else if (entry->action && entry->action->isEnabled() && entry->action->isVisible() &&
                   !source.isEmpty() && source == m_remoteTabs.value(tabPage(activePaneIndex())).id) {
            entry->action->trigger();
        } else {
            statusBar()->showMessage(tr("当前标签已更改，请重新选择操作"), 3500);
        }
    });
    palette->open();
}

void SessionWindow::setupMenus()
{
    menuBar()->setNativeMenuBar(true);
    m_fileMenu = menuBar()->addMenu(tr("文件(&F)"));
    connect(m_fileMenu->addAction(QIcon::fromTheme("document-open"), tr("打开")),
            &QAction::triggered, this, &SessionWindow::sftpOpenCurrent);
    m_fileMenu->addSeparator();
    connect(m_fileMenu->addAction(QIcon::fromTheme("document-send"), tr("上传文件…")),
            &QAction::triggered, this, &SessionWindow::sftpUploadFiles);
    connect(m_fileMenu->addAction(QIcon::fromTheme("folder-new"), tr("上传文件夹…")),
            &QAction::triggered, this, &SessionWindow::sftpUploadFolder);
#ifdef REMMINA_HAVE_KIO
    connect(m_fileMenu->addAction(WorkspaceIcons::icon(Glyph::Files), tr("预览并上传目录内容…")),
            &QAction::triggered, this, [this] {
                if (auto *page = currentSftpPage()) page->uploadDirectoryContents();
            });
#endif
    connect(m_fileMenu->addAction(QIcon::fromTheme("document-save"), tr("下载到…")),
            &QAction::triggered, this, &SessionWindow::sftpDownloadSelected);
    m_fileMenu->addSeparator();
    connect(m_fileMenu->addAction(QIcon::fromTheme("folder-new"), tr("新建文件夹…")),
            &QAction::triggered, this, &SessionWindow::sftpCreateFolder);
    connect(m_fileMenu->addAction(QIcon::fromTheme("edit-rename"), tr("重命名…")),
            &QAction::triggered, this, &SessionWindow::sftpRenameSelected);
    connect(m_fileMenu->addAction(QIcon::fromTheme("edit-delete"), tr("删除")),
            &QAction::triggered, this, &SessionWindow::sftpDeleteSelected);
    m_fileMenu->addSeparator();
    connect(m_fileMenu->addAction(WorkspaceIcons::icon(Glyph::Refresh), tr("刷新")),
            &QAction::triggered, this, &SessionWindow::reconnectCurrent);
#ifdef REMMINA_HAVE_KIO
    m_fileMenu->addSeparator();
    auto *transfer = m_fileMenu->addAction(tr("允许 AI 传输文件…"));
    m_transfer = transfer;
    transfer->setIcon(WorkspaceIcons::icon(Glyph::Shield));
    transfer->setObjectName(QStringLiteral("allowAgentFileTransfer"));
    auto *revoke = m_fileMenu->addAction(tr("撤销 AI 文件传输权限"));
    revoke->setObjectName(QStringLiteral("revokeAgentFileTransfer"));
    connect(m_fileMenu, &QMenu::aboutToShow, this, [this, revoke] {
        const auto *page = currentSftpPage();
        revoke->setEnabled(page && page->agentFileAccessAllowed());
    });
    connect(revoke, &QAction::triggered, this, [this] {
        if (auto *page = currentSftpPage()) page->setAgentFileAccess(false);
        updateWorkspace();
    });
    connect(transfer, &QAction::triggered, this, [this] {
        QPointer<SftpSessionPage> page = currentSftpPage();
        if (!page) return;
        const QUrl expected = page->agentTransferCandidate();
        QDialog dialog(this);
        dialog.setObjectName(QStringLiteral("agentFileTransferConsent"));
        dialog.setWindowTitle(tr("允许 AI 传输文件"));
        dialog.setMinimumWidth(505);
        auto *layout = new QVBoxLayout(&dialog);
        layout->setSpacing(12);
        auto *form = new QFormLayout;
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setVerticalSpacing(8);
        layout->addLayout(form);

        // These are view-only fields. A wrapping QLabel may clip the second
        // line of a long URL; never put credentials or query values here.
        const auto readOnlyField = [&dialog](const QString &text, const QString &name) {
            auto *field = new QLineEdit(text, &dialog);
            field->setObjectName(name);
            field->setReadOnly(true);
            field->setMinimumHeight(field->fontMetrics().height() + 6);
            field->setCursorPosition(0);
            field->setDragEnabled(false);
            return field;
        };
        const QUrl root = page->agentServerRoot();
        const QUrl endpoint = expected.isValid() ? expected : root;
        if (endpoint.isValid()) {
            const QString server = tr("%1  ·  %2").arg(endpoint.scheme().toUpper(),
                endpoint.authority(QUrl::RemoveUserInfo | QUrl::PrettyDecoded));
            form->addRow(tr("服务器"), readOnlyField(server, QStringLiteral("agentFileTransferServer")));
        }
        auto *remote = readOnlyField(expected.isValid() ? expected.path(QUrl::PrettyDecoded) : QString(),
                                     QStringLiteral("agentFileTransferRemote"));
        if (!expected.isValid()) remote->setPlaceholderText(tr("请先打开要授权的服务器目录"));
        form->addRow(tr("远端目录"), remote);
        auto *useRoot = new QCheckBox(tr("授权整个远端根目录 /"), &dialog);
        useRoot->setObjectName(QStringLiteral("agentUseServerRoot"));
        useRoot->setVisible(root.isValid() && expected != root &&
                            endpoint.authority() == root.authority());
        form->addRow(QString(), useRoot);

        auto *localField = new QLineEdit(&dialog);
        localField->setObjectName(QStringLiteral("agentFileTransferLocal"));
        localField->setMinimumHeight(localField->fontMetrics().height() + 6);
        localField->setPlaceholderText(tr("选择或输入绝对路径"));
        if (!page->agentLocalScope().isEmpty()) localField->setText(page->agentLocalScope());
        auto *pick = new QPushButton(tr("浏览…"), &dialog);
        auto *localRow = new QHBoxLayout;
        localRow->setSpacing(6);
        localRow->addWidget(localField, 1);
        localRow->addWidget(pick);
        auto *localLabel = new QLabel(tr("本地目录"), &dialog);
        localLabel->setBuddy(localField);
        form->addRow(localLabel, localRow);
        localField->setFocus();

        if (page->agentFileAccessAllowed()) {
            form->addRow(tr("已授权远端"), readOnlyField(page->agentFileScope(),
                                                        QStringLiteral("agentFileGrantedRemote")));
            form->addRow(tr("已授权本地"), readOnlyField(page->agentLocalScope(),
                                                        QStringLiteral("agentFileGrantedLocal")));
        }
        auto *note = new QLabel(tr("选择 / 将授权该端所有可访问的目录。一次确认即可在这两个目录及其子目录中反复上传或下载。"
                                  "默认不覆盖文件。权限仅用于此标签页，可随时撤销，关闭标签页后失效。"), &dialog);
        note->setWordWrap(true);
        layout->addWidget(note);
        auto *error = new QLabel(&dialog);
        error->setObjectName(QStringLiteral("agentFileTransferError"));
        error->setWordWrap(true);
        error->hide();
        layout->addWidget(error);
        auto *buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
        buttons->button(QDialogButtonBox::Ok)->setText(tr("允许传输"));
        layout->addWidget(buttons);
        const auto updateGrant = [=] {
            error->hide();
            const auto target = useRoot->isChecked() ? root : expected;
            remote->setText(target.path(QUrl::PrettyDecoded));
            remote->setCursorPosition(0);
            buttons->button(QDialogButtonBox::Ok)->setEnabled(target.isValid() && !localField->text().isEmpty());
        };
        connect(localField, &QLineEdit::textChanged, &dialog, updateGrant);
        connect(useRoot, &QCheckBox::toggled, &dialog, updateGrant);
        updateGrant();
        connect(pick, &QPushButton::clicked, &dialog, [=, &dialog] {
            const QString directory = QFileDialog::getExistingDirectory(&dialog, tr("选择本地传输目录"), localField->text());
            if (!directory.isEmpty()) localField->setText(directory);
        });
        connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, &dialog, [=, this, &dialog] {
            const bool wholeServer = useRoot->isChecked();
            if (!page || currentSftpPage() != page ||
                (wholeServer ? page->agentServerRoot() != root : page->agentTransferCandidate() != expected)) {
                error->show();
                error->setText(tr("远端目录已变更或正在载入。请关闭此窗口，在目标目录重新打开。"));
                return;
            }
            if (!page->setAgentTransferScope(wholeServer ? root : expected, localField->text())) {
                error->show();
                error->setText(tr("请输入本地绝对目录，可选择 /。不支持符号链接或直接选择主目录。"));
                return;
            }
            dialog.accept();
        });
        dialog.exec();
        updateWorkspace();
    });
#endif
    m_fileMenu->setEnabled(false);
    auto *sessionMenu = menuBar()->addMenu(tr("会话(&S)"));
    auto *manager = sessionMenu->addAction(QIcon::fromTheme("network-server"), tr("打开连接管理器…"));
    manager->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    connect(manager, &QAction::triggered, this, &SessionWindow::showConnectionManager);
    auto *live = sessionMenu->addAction(QIcon::fromTheme("view-list-details"), tr("远程标签页与 AI 活动…"));
    connect(live, &QAction::triggered, this, [] {
        for (auto *widget : QApplication::topLevelWidgets())
            if (widget->inherits("MainWindow")) {
                QMetaObject::invokeMethod(widget, "showSessionManager", Qt::QueuedConnection);
                break;
            }
    });
    auto *clone = sessionMenu->addAction(QIcon::fromTheme("tab-duplicate"), tr("克隆当前会话"));
    clone->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+D")));
    connect(clone, &QAction::triggered, this, &SessionWindow::cloneCurrentSession);
    sessionMenu->addSeparator();
    auto *reconnect = sessionMenu->addAction(WorkspaceIcons::icon(Glyph::Refresh), tr("重新连接"));
    m_reconnect = reconnect;
    reconnect->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+R")));
    connect(reconnect, &QAction::triggered, this, &SessionWindow::reconnectCurrent);
    auto *sftp = sessionMenu->addAction(WorkspaceIcons::icon(Glyph::Files), tr("打开远程文件"));
    m_switchPane = sftp;
    sftp->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")));
    connect(sftp, &QAction::triggered, this, &SessionWindow::openCurrentSftp);
    const auto panelAction = [this, sessionMenu](SshWorkspace::Panel panel, Glyph icon,
                                                const QString &name, const QString &label) {
        auto *action = sessionMenu->addAction(WorkspaceIcons::icon(icon), label);
        action->setObjectName(name);
        action->setCheckable(true);
        connect(action, &QAction::triggered, this, [this, panel](bool open) {
            if (auto *page = qobject_cast<SshSessionPage *>(m_tabs->currentWidget())) {
                page->workspace()->setExpanded(panel, open);
                if (!open && !m_filesFocused) page->focusTerminal();
            }
        });
        return action;
    };
    m_performance = panelAction(SshWorkspace::Performance, Glyph::Activity, "sshPerformance", tr("性能监控"));
    m_performance->setIconText(tr("性能"));
    m_performance->setToolTip(tr("展开或收起主机性能面板，收起后暂停监控"));
    m_processes = panelAction(SshWorkspace::Processes, Glyph::Processes, "sshProcesses", tr("进程管理"));
    m_processes->setIconText(tr("进程"));
    m_processes->setToolTip(tr("展开或收起远端进程列表"));
    m_forwarding = panelAction(SshWorkspace::Forwarding, Glyph::Ports, "sshForwarding", tr("端口转发"));
    m_collapsePanels = sessionMenu->addAction(tr("收起所有面板"));
    m_collapsePanels->setObjectName(QStringLiteral("collapseSshPanels"));
    connect(m_collapsePanels, &QAction::triggered, this, [this] {
        auto *page = qobject_cast<SshSessionPage *>(m_tabs->currentWidget());
        if (!page) return;
        endSplit();
        for (auto panel : {SshWorkspace::Performance, SshWorkspace::Processes, SshWorkspace::Forwarding})
            page->workspace()->setExpanded(panel, false);
        page->focusTerminal();
        updateWindowTitle();
    });
    m_splitAction = sessionMenu->addAction(WorkspaceIcons::icon(Glyph::Rows),
                                            tr("同屏显示终端与文件"));
    m_splitAction->setObjectName(QStringLiteral("splitSession"));
    m_splitAction->setCheckable(true);
    connect(m_splitAction, &QAction::triggered, this, &SessionWindow::toggleSplit);
    m_sideBySide = sessionMenu->addAction(WorkspaceIcons::icon(Glyph::Columns), tr("左右排列终端与文件"));
    m_sideBySide->setObjectName(QStringLiteral("sessionSideBySide"));
    m_sideBySide->setCheckable(true);
    m_sideBySide->setChecked(QSettings().value(QStringLiteral("frontend/sideBySide"), false).toBool());
    m_sideBySide->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+L")));
    m_sideBySide->setVisible(false);
    connect(m_sideBySide, &QAction::toggled, this, [this](bool columns) {
        rememberSplitLayout();
        QSettings().setValue(QStringLiteral("frontend/sideBySide"), columns);
        applySplitLayout();
        updateWorkspace();
    });
#ifdef REMMINA_HAVE_KIO
    m_directoryPreview = sessionMenu->addAction(WorkspaceIcons::icon(Glyph::Folder),
                                               tr("跟随终端目录（只读预览）"));
    m_directoryPreview->setObjectName(QStringLiteral("followDirectoryPreview"));
    m_directoryPreview->setCheckable(true);
    m_directoryPreview->setIconText(tr("跟随预览"));
    m_directoryPreview->setToolTip(tr("仅预览同一终端报告的近期 SFTP 目录快照，不切换文件页或发送命令"));
    connect(m_directoryPreview, &QAction::toggled, this, [this](bool on) {
        if (!on) return;
        auto *files = qobject_cast<SftpSessionPage *>(m_splitFiles);
        if (!canPreviewDirectory() || !files->directoryPreviewRoot().isValid()) {
            m_directoryPreview->setChecked(false);
            statusBar()->showMessage(tr("请先在此连接的文件页确认目录，已授权时请回到授权目录"), 5000);
            return;
        }
        new SshDirectoryPreview(qobject_cast<SshSessionPage *>(m_splitTerminal), files, m_directoryPreview);
    });
#endif
    sessionMenu->addSeparator();
    auto *previous = sessionMenu->addAction(tr("上一个标签页"));
    previous->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+PgUp")));
    connect(previous, &QAction::triggered, this, &SessionWindow::previousTab);
    auto *next = sessionMenu->addAction(tr("下一个标签页"));
    next->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+PgDown")));
    connect(next, &QAction::triggered, this, &SessionWindow::nextTab);
    sessionMenu->addSeparator();
    auto *close = sessionMenu->addAction(QIcon::fromTheme("tab-close"), tr("关闭当前标签页"));
    close->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+W")));
    connect(close, &QAction::triggered, this, &SessionWindow::closeCurrentTab);

    auto *editMenu = menuBar()->addMenu(tr("编辑(&E)"));
    auto *copy = editMenu->addAction(QIcon::fromTheme("edit-copy"), tr("复制"));
    copy->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
    connect(copy, &QAction::triggered, this, &SessionWindow::copyCurrent);
    auto *cut = editMenu->addAction(QIcon::fromTheme("edit-cut"), tr("剪切"));
    cut->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+X")));
    connect(cut, &QAction::triggered, this, &SessionWindow::cutCurrent);
    auto *paste = editMenu->addAction(QIcon::fromTheme("edit-paste"), tr("粘贴"));
    m_paste = paste;
    paste->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    connect(paste, &QAction::triggered, this, &SessionWindow::pasteCurrent);
    auto *find = editMenu->addAction(WorkspaceIcons::icon(Glyph::Search), tr("查找…"));
    m_find = find;
    find->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    connect(find, &QAction::triggered, this, &SessionWindow::findCurrent);

    auto *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    auto *zoomIn = viewMenu->addAction(QIcon::fromTheme("zoom-in"), tr("放大字体"));
    zoomIn->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+=")));
    connect(zoomIn, &QAction::triggered, this, &SessionWindow::zoomInCurrent);
    auto *zoomOut = viewMenu->addAction(QIcon::fromTheme("zoom-out"), tr("缩小字体"));
    zoomOut->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+-")));
    connect(zoomOut, &QAction::triggered, this, &SessionWindow::zoomOutCurrent);
    m_resetZoom = viewMenu->addAction(WorkspaceIcons::icon(Glyph::Undo), tr("还原终端字号"));
    m_resetZoom->setObjectName(QStringLiteral("terminalZoomReset"));
    m_resetZoom->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+0")));
    connect(m_resetZoom, &QAction::triggered, this, [this] {
        if (auto *page = currentSshPage()) page->resetZoom();
    });
    m_appearance = viewMenu->addAction(WorkspaceIcons::icon(Glyph::Settings), tr("终端外观…"));
    m_appearance->setObjectName(QStringLiteral("editTerminalAppearance"));
    m_appearance->setToolTip(tr("预览配色、等宽字体、字号和光标闪烁"));
    connect(m_appearance, &QAction::triggered, this, [this] {
        if (auto *page = currentSshPage()) page->editAppearance();
    });
    viewMenu->addSeparator();
    auto *fullscreen = viewMenu->addAction(QIcon::fromTheme("view-fullscreen"), tr("全屏"));
    fullscreen->setShortcut(Qt::Key_F11);
    connect(fullscreen, &QAction::triggered, this, &SessionWindow::toggleFullscreen);

    auto *palette = sessionMenu->addAction(WorkspaceIcons::icon(Glyph::Grid), tr("快速切换…"));
    palette->setObjectName(QStringLiteral("sessionQuickSwitch"));
    palette->setIconText(tr("速切"));
    palette->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+P")));
    palette->setToolTip(tr("快速切换标签、搜索操作或复制命令片段 (Ctrl+Shift+P)"));
    connect(palette, &QAction::triggered, this, [this, manager, live, zoomIn, zoomOut, fullscreen] {
        QList<QAction *> actions{m_switchPane, m_splitAction, m_sideBySide, m_find, manager, live, fullscreen};
        if (m_performance->isVisible()) actions << m_performance << m_processes << m_forwarding << m_collapsePanels;
        if (currentSshPage()) actions << m_appearance << zoomIn << zoomOut << m_resetZoom;
        showPalette(actions);
    });

    // Keep the native menu and all existing shortcuts. Only high-frequency
    // controls sit on the strip; Qt provides keyboard-accessible overflow.
    m_workspace = new WorkspaceBar(tr("会话工作区"), this);
    addToolBar(m_workspace);
    m_workspace->setObjectName(QStringLiteral("sessionWorkspace"));
    WorkspaceChrome::toolbar(m_workspace);
    m_workspace->setMovable(false);
    m_workspace->setFloatable(false);
    m_workspace->setContextMenuPolicy(Qt::PreventContextMenu);
    m_workspace->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_workspace->setIconSize(QSize(18, 18));
    m_workspace->setContentsMargins(6, 1, 6, 1);
    m_input = m_workspace->addAction(WorkspaceIcons::icon(Glyph::Terminal), tr("终端"));
    m_input->setObjectName(QStringLiteral("sessionInputStatus"));
    connect(m_input, &QAction::triggered, live, &QAction::trigger);
    if (m_transfer) m_workspace->addAction(m_transfer);
    m_splitAccessStatus = m_workspace->addAction(WorkspaceIcons::icon(Glyph::Shield), tr("文件权限"));
    m_splitAccessStatus->setObjectName(QStringLiteral("splitFileGrantStatus"));
    m_splitAccessStatus->setVisible(false);
    connect(m_splitAccessStatus, &QAction::triggered, this, [this] { focusSplitPane(true); });
    auto *space = new QWidget(m_workspace);
    space->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_workspace->addWidget(space);
    sftp->setObjectName(QStringLiteral("switchSessionPane"));
    find->setObjectName(QStringLiteral("findInSession"));
    reconnect->setIconText(tr("重连"));
    m_workspace->addAction(palette);
    m_workspace->addActions({m_performance, m_processes, m_forwarding});
    m_workspace->addAction(sftp);
    m_workspace->addAction(m_splitAction);
    m_workspace->addAction(m_sideBySide);
    if (m_directoryPreview) m_workspace->addAction(m_directoryPreview);
    m_workspace->addAction(reconnect);
    m_workspace->addAction(find);
    auto *menuAction = m_workspace->addAction(WorkspaceIcons::icon(Glyph::Menu), tr("菜单"));
    menuAction->setObjectName(QStringLiteral("sessionWorkspaceMenu"));
    auto *extra = qobject_cast<QToolButton *>(m_workspace->widgetForAction(menuAction));
    extra->setObjectName(QStringLiteral("sessionMore"));
    extra->setAccessibleName(tr("会话菜单"));
    extra->setFocusPolicy(Qt::StrongFocus);
    extra->setToolTip(tr("会话菜单 (Ctrl+Shift+F10)"));
    extra->setToolButtonStyle(extra->icon().isNull() ? Qt::ToolButtonTextOnly : Qt::ToolButtonIconOnly);
    extra->setPopupMode(QToolButton::InstantPopup);
    extra->setAutoRaise(true);
    auto *more = new QMenu(extra);
    more->addActions({manager, clone, live});
    more->addSeparator();
    const QList<QMenu *> sections{m_fileMenu, sessionMenu, editMenu, viewMenu};
    for (auto *section : sections) {
        more->addMenu(section);
        for (auto *action : section->actions())
            if (!action->shortcut().isEmpty()) addAction(action);
    }
    more->addSeparator();
    more->addAction(close);
    // The toolbar button already inherits its default action's menu. Setting
    // both makes Qt synthesize a redundant one-item "Menu >" popup.
    menuAction->setMenu(more);
    const auto popup = [this, extra](QMenu *menu) {
        if (!menu->isEnabled()) return;
        const auto corner = extra->isVisible() ? extra->mapToGlobal(QPoint(0, extra->height()))
                                               : mapToGlobal(QPoint(8, m_workspace->height()));
        menu->popup(corner);
        menu->setActiveAction(menu->actions().constFirst());
    };
    auto *menuKey = new QShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F10")), this);
    connect(menuKey, &QShortcut::activated, this, [popup, more] { popup(more); });
    if (!menuBar()->isNativeMenuBar()) {
        auto *showBar = viewMenu->addAction(tr("显示菜单栏"));
        showBar->setObjectName(QStringLiteral("sessionShowMenuBar"));
        showBar->setCheckable(true);
        showBar->setChecked(QSettings().value(QStringLiteral("frontend/sessionMenuBar"), false).toBool());
        connect(showBar, &QAction::toggled, this, [this](bool visible) {
            QSettings().setValue(QStringLiteral("frontend/sessionMenuBar"), visible);
            updateWorkspace();
        });
        for (auto *section : sections) {
            auto *key = new QShortcut(QKeySequence::mnemonic(section->title()), m_workspace);
            key->setEnabled(!showBar->isChecked());
            connect(showBar, &QAction::toggled, key, [key](bool visible) { key->setEnabled(!visible); });
            connect(key, &QShortcut::activated, this, [section, popup] { popup(section); });
        }
    }
}

// The file browser keeps its tab identity, agent permissions and transfer
// jobs. While docked, only its place in QTabWidget is held by a lightweight
// slot; all public tab operations still address the actual file page.
QWidget *SessionWindow::tabPage(int index) const
{
    auto *page = m_tabs->widget(index);
    return page && page == m_fileSlot ? m_splitFiles : page;
}

int SessionWindow::tabIndex(QWidget *page) const
{
    return m_tabs->indexOf(page && page == m_splitFiles ? m_fileSlot : page);
}

int SessionWindow::activePaneIndex() const
{
    // "selected" follows the tab bar. "active" follows focus in a split.
    return m_filesFocused ? tabIndex(m_splitFiles) : m_tabs->currentIndex();
}

void SessionWindow::swapFileTab(QWidget *from, QWidget *to)
{
    const int index = m_tabs->indexOf(from);
    Q_ASSERT(index >= 0);
    const auto icon = m_tabs->tabIcon(index);
    const auto text = m_tabs->tabText(index);
    const auto tip = m_tabs->tabToolTip(index);
    const auto accessible = m_tabs->tabBar()->accessibleTabName(index);
    const bool selected = m_tabs->currentWidget() == from;
    const QSignalBlocker block(m_tabs);
    m_tabs->removeTab(index);
    m_tabs->insertTab(index, to, icon, text);
    m_tabs->setTabToolTip(index, tip);
    m_tabs->tabBar()->setAccessibleTabName(index, accessible);
    if (selected) m_tabs->setCurrentWidget(to);
}

void SessionWindow::focusSplitPane(bool files)
{
    if (!m_splitFiles || m_changingSplit) return;
    m_filesFocused = files;
    statusBar()->clearMessage();
    updateWindowTitle();
    if (files) {
        if (auto *view = m_splitFiles->findChild<QTableView *>()) view->setFocus();
    } else if (auto *terminal = currentSshPage()) {
        if (terminal->inputOwner() == QStringLiteral("mcp")) m_tabs->tabBar()->setFocus();
        else terminal->focusTerminal();
    }
}

void SessionWindow::toggleSplit()
{
#ifdef REMMINA_HAVE_KIO
    if (m_changingSplit) return;
    if (m_splitFiles) {
        auto *target = m_filesFocused ? m_splitFiles : m_splitTerminal;
        endSplit();
        m_tabs->setCurrentWidget(target);
        if (auto *ssh = currentSshPage()) ssh->focusTerminal();
        return;
    }
    const QScopedValueRollback<bool> changing(m_changingSplit, true);
    auto *terminal = currentSshPage();
    auto *files = currentSftpPage();
    const bool fromFiles = files != nullptr;
    if (fromFiles) terminal = qobject_cast<SshSessionPage *>(matchingPage(files));
    if (!terminal) return;
    if (!files) files = qobject_cast<SftpSessionPage *>(matchingPage(terminal));
    if (!files) {
        // Only this explicit user action can create a new file tab.
        addSftpSession(terminal->profile(), false, terminal->directorySourceId());
        files = currentSftpPage();
    }
    if (!files || !sameFileDestination(terminal->profile(), files->profile())) return;
    rememberPair(terminal, files);
    m_tabs->setCurrentWidget(terminal);
    m_splitTerminal = terminal;
    m_splitFiles = files;
    m_fileSlot = new QWidget;
    swapFileTab(files, m_fileSlot);
    m_workspaceSplit->addWidget(files);
    files->show();
    applySplitLayout();
    m_filesFocused = fromFiles;
    updateWindowTitle();
    if (fromFiles) {
        if (auto *view = files->findChild<QTableView *>()) view->setFocus();
    } else {
        terminal->focusTerminal();
    }
#endif
}

void SessionWindow::rememberSplitLayout()
{
    if (!m_splitFiles) return;
    const auto parts = m_workspaceSplit->sizes();
    if (parts.size() != 2 || parts.first() + parts.last() < 1) return;
    const int share = parts.first() * 1000 / (parts.first() + parts.last());
    QSettings().setValue(splitRatioKey(m_workspaceSplit->orientation() == Qt::Horizontal),
                         qBound(200, share, 800));
}

void SessionWindow::applySplitLayout()
{
    if (!m_splitFiles || !m_sideBySide) return;
    const bool columns = m_sideBySide->isChecked() && roomForColumns(m_workspaceSplit);
    m_workspaceSplit->setOrientation(columns ? Qt::Horizontal : Qt::Vertical);
    const int extent = columns ? m_workspaceSplit->width() : m_workspaceSplit->height();
    if (extent < 1) return;
    const int fileExtent = columns ? (extent * 46 / 100)
        : qBound(extent * 47 / 100, m_splitFiles->fontMetrics().height() * 6 + 60, extent * 65 / 100);
    const int fallback = (extent - fileExtent) * 1000 / extent;
    const int share = qBound(200, QSettings().value(splitRatioKey(columns), fallback).toInt(), 800);
    m_workspaceSplit->setSizes({share, 1000 - share});
}

void SessionWindow::endSplit()
{
    if (!m_splitFiles || m_changingSplit) return;
    const QScopedValueRollback<bool> changing(m_changingSplit, true);
    if (m_directoryPreview) m_directoryPreview->setChecked(false);
    rememberSplitLayout();
    swapFileTab(m_fileSlot, m_splitFiles);
    m_fileSlot->deleteLater();
    m_fileSlot = nullptr;
    m_splitTerminal = nullptr;
    m_splitFiles = nullptr;
    m_filesFocused = false;
    updateWindowTitle();
}

void SessionWindow::rememberPair(QWidget *ssh, QWidget *files)
{
    if (!ssh || !files || ssh == files) return;
    if (auto *old = m_companions.take(ssh)) m_companions.remove(old);
    if (auto *old = m_companions.take(files)) m_companions.remove(old);
    m_companions.insert(ssh, files);
    m_companions.insert(files, ssh);
    updateWorkspace();
}

QWidget *SessionWindow::matchingPage(QWidget *source) const
{
#ifdef REMMINA_HAVE_KIO
    auto *ssh = qobject_cast<SshSessionPage *>(source);
    auto *files = qobject_cast<SftpSessionPage *>(source);
    if (!ssh && !files) return nullptr;
    auto matches = [&](QWidget *candidate) {
        if (ssh) {
            auto *other = qobject_cast<SftpSessionPage *>(candidate);
            return other && sameFileDestination(ssh->profile(), other->profile());
        }
        auto *other = qobject_cast<SshSessionPage *>(candidate);
        return other && sameFileDestination(files->profile(), other->profile());
    };
    if (auto *prior = m_companions.value(source); prior && matches(prior)) return prior;
    for (int i = 0; i < m_tabs->count(); ++i)
        if (matches(tabPage(i))) return tabPage(i);
#else
    Q_UNUSED(source)
#endif
    return nullptr;
}

bool SessionWindow::canPreviewDirectory() const
{
#ifdef REMMINA_HAVE_KIO
    const auto *terminal = qobject_cast<SshSessionPage *>(m_splitTerminal);
    const auto *files = qobject_cast<SftpSessionPage *>(m_splitFiles);
    return terminal && files && !terminal->agentOrigin() &&
        terminal->inputOwner() != QStringLiteral("mcp") && terminal->agentSessionRunning() &&
        !terminal->directorySourceId().isEmpty() &&
        m_remoteTabs.value(m_splitFiles).directorySource == terminal->directorySourceId() &&
        m_companions.value(m_splitTerminal) == files &&
        sameFileDestination(terminal->profile(), files->profile());
#else
    return false;
#endif
}

void SessionWindow::updateWorkspace()
{
    if (!m_workspace) return;
    auto *ssh = currentSshPage();
    auto *files = currentSftpPage();
    const bool paired = matchingPage(m_tabs->currentWidget()) != nullptr;
    m_fileMenu->setEnabled(files != nullptr);
    m_workspace->setVisible(ssh || files);
    if (auto *show = findChild<QAction *>(QStringLiteral("sessionShowMenuBar")))
        menuBar()->setVisible((!ssh && !files) || show->isChecked());
    m_input->setVisible(ssh != nullptr);
    // Keep controls on screen while the user is focused on the paired file pane.
    auto *terminal = qobject_cast<SshSessionPage *>(m_tabs->currentWidget());
    for (auto *action : {m_performance, m_processes, m_forwarding, m_collapsePanels})
        action->setVisible(terminal != nullptr);
    if (terminal) {
        auto *panels = terminal->workspace();
        m_performance->setChecked(panels->expanded(SshWorkspace::Performance));
        m_processes->setChecked(panels->expanded(SshWorkspace::Processes));
        m_forwarding->setChecked(panels->expanded(SshWorkspace::Forwarding));
        const auto count = panels->forwardCount();
        m_forwarding->setIconText(count ? tr("端口转发 · %1").arg(count) : tr("端口转发"));
        m_forwarding->setToolTip(count ? tr("%1 条转发运行中，收起面板不会停止转发").arg(count)
                                      : tr("管理本地、远程和动态 SOCKS 端口转发"));
        m_collapsePanels->setEnabled(m_splitFiles || m_performance->isChecked() ||
                                     m_processes->isChecked() || m_forwarding->isChecked());
    }
    m_paste->setEnabled(!ssh || ssh->inputOwner() != QStringLiteral("mcp"));
    if (ssh) {
        const QString owner = ssh->inputOwner() == QStringLiteral("mcp") ? tr("AI 控制")
            : ssh->inputOwner() == QStringLiteral("user") ? tr("手动控制") : tr("共享输入");
        m_input->setText(tr("SSH · %1").arg(owner));
        m_input->setToolTip(tr("查看终端输入归属和 AI 活动"));
    }
    bool canSearch = ssh;
#ifdef REMMINA_HAVE_KIO
    m_splitAction->setVisible(ssh || (files && paired));
    m_splitAction->setChecked(m_splitFiles != nullptr);
    m_sideBySide->setVisible(m_splitFiles != nullptr);
    m_sideBySide->setEnabled(roomForColumns(m_workspaceSplit));
    m_sideBySide->setIconText(tr("左右"));
    m_sideBySide->setToolTip(m_sideBySide->isChecked() ? tr("改为上下排列 (Ctrl+Shift+L)")
                                                       : tr("改为左右排列 (Ctrl+Shift+L)"));
    m_sideBySide->setIcon(WorkspaceIcons::icon(Glyph::Columns));
    const auto *side = qobject_cast<SftpSessionPage *>(m_splitFiles);
    m_splitAccessStatus->setVisible(ssh && side);
    if (side) {
        const auto label = fileAccessLabel(side);
        m_splitAccessStatus->setText(label);
        m_splitAccessStatus->setToolTip(tr("%1。切换到文件页查看权限，不会授予访问。").arg(label));
    }
    const bool preview = canPreviewDirectory();
    m_directoryPreview->setVisible(preview);
    if (!preview) m_directoryPreview->setChecked(false);
    m_splitAction->setIconText(tr("同屏"));
    m_splitAction->setToolTip(m_splitFiles ? tr("只显示当前操作的标签页")
        : paired ? tr("同屏显示已打开的终端与文件") : tr("打开此连接的 SFTP 并与终端同屏显示"));
    m_transfer->setVisible(files != nullptr);
    if (files) {
        const auto label = fileAccessLabel(files);
        m_transfer->setText(files->agentFileAccessAllowed() ? tr("%1 · 查看或更改…").arg(label)
                                                           : tr("允许 AI 传输文件…"));
        m_transfer->setIconText(label);
        m_transfer->setToolTip(tr("%1。查看或更改当前文件页的 AI 传输权限。").arg(label));
        canSearch = files->metaObject()->indexOfMethod("showFileFilter()") >= 0;
    }
    m_switchPane->setVisible(ssh || files);
    m_switchPane->setIcon(WorkspaceIcons::icon(ssh ? Glyph::Files : paired ? Glyph::Terminal : Glyph::Refresh));
    m_switchPane->setText(ssh ? (paired ? tr("切换到文件") : tr("打开远程文件"))
        : paired ? tr("返回终端") : tr("刷新远程文件"));
    m_switchPane->setIconText(ssh ? tr("文件") : paired ? tr("终端") : tr("刷新"));
#else
    m_switchPane->setVisible(false);
    m_splitAction->setVisible(false);
#endif
    m_appearance->setEnabled(ssh);
    m_resetZoom->setEnabled(ssh);
    m_find->setEnabled(canSearch);
    m_find->setIconText(files ? tr("筛选") : tr("查找"));
    m_reconnect->setText(files ? tr("刷新") : tr("重新连接"));
    m_reconnect->setIconText(files ? tr("刷新") : tr("重连"));
    // Keep file actions in the file browser itself; shortcuts and menu items
    // remain live even when their duplicate toolbar buttons are removed.
    auto *end = m_workspace->findChild<QAction *>(QStringLiteral("sessionWorkspaceMenu"));
    for (auto *action : {m_switchPane, m_splitAction, m_reconnect, m_find}) {
        const bool needed = ssh || (files && paired && (action == m_switchPane || action == m_splitAction));
        if (needed && !m_workspace->actions().contains(action))
            m_workspace->insertAction(action == m_switchPane || action == m_splitAction ? m_sideBySide : end, action);
        else if (!needed && m_workspace->actions().contains(action))
            m_workspace->removeAction(action);
    }
    static_cast<WorkspaceBar *>(m_workspace)->adapt(m_workspace->width());
}

void SessionWindow::closeCurrentTab()
{
    if (m_tabs && m_tabs->currentIndex() >= 0)
        closeTab(activePaneIndex());
}

void SessionWindow::closeEvent(QCloseEvent *event)
{
#ifdef REMMINA_HAVE_KIO
    for (int i = m_tabs->count() - 1; i >= 0; --i) {
        if (auto *files = qobject_cast<SftpSessionPage *>(tabPage(i)); files && !files->closeTextEditors()) {
            event->ignore();
            return;
        }
    }
#endif
    QMainWindow::closeEvent(event);
    if (!event->isAccepted()) return;
    // WA_DeleteOnClose deletes later. A quick reconnect must not attach a
    // fresh terminal and its forwards to a window already scheduled to die.
    if (!m_registryKey.isEmpty() && sessionWindows().value(m_registryKey) == this)
        sessionWindows().remove(m_registryKey);
    endSplit();
    for (int i = m_tabs->count() - 1; i >= 0; --i) {
        if (qobject_cast<SshSessionPage *>(tabPage(i))) removeTab(i);
#ifdef REMMINA_HAVE_KIO
        else if (qobject_cast<SftpSessionPage *>(tabPage(i))) removeTab(i);
#endif
    }
}

void SessionWindow::closeTab(int index)
{
#ifdef REMMINA_HAVE_KIO
    if (auto *files = qobject_cast<SftpSessionPage *>(tabPage(index))) {
        QPointer<SftpSessionPage> target(files);
        if (!files->closeTextEditors() || !target) return;
        index = tabIndex(target);
        if (index < 0) return;
    }
#endif
    removeTab(index);
    if (m_tabs->count() == 0) close();
}

void SessionWindow::removeTab(int index)
{
    QWidget *page = tabPage(index);
    if (page == m_splitFiles || page == m_splitTerminal) endSplit();
    if (!page)
        return;
    auto *ssh = qobject_cast<SshSessionPage *>(page);
    if (ssh) SessionManager::instance().remove(ssh->agentSessionId());
#ifdef REMMINA_HAVE_KIO
    if (auto *files = qobject_cast<SftpSessionPage *>(page)) files->setAgentFileAccess(false);
#endif
    m_remoteTabs.remove(page);
    if (QWidget *other = m_companions.take(page)) m_companions.remove(other);
    m_tabs->removeTab(index);
    updateWorkspace();
    if (ssh) {
        // Closing the last tab destroys the SessionWindow. Keep the hidden
        // terminal independent until its PTY has been reaped.
        ssh->hide();
        ssh->setParent(nullptr);
        ssh->closeSessionAsync();
    } else {
        page->deleteLater();
    }
}

void SessionWindow::nextTab()
{
    if (m_tabs->count() > 1)
        m_tabs->setCurrentIndex((m_tabs->currentIndex() + 1) % m_tabs->count());
}

void SessionWindow::previousTab()
{
    if (m_tabs->count() > 1)
        m_tabs->setCurrentIndex((m_tabs->currentIndex() - 1 + m_tabs->count()) % m_tabs->count());
}

void SessionWindow::showConnectionManager()
{
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        if (widget && widget->inherits("MainWindow")) {
            QMetaObject::invokeMethod(widget, "showMainWindow", Qt::QueuedConnection);
            return;
        }
    }
}

void SessionWindow::cloneCurrentSession()
{
    if (auto *page = currentSshPage()) {
        addSshSession(page->profile());
        return;
    }
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) {
        addSftpSession(page->profile(), true);
        return;
    }
#endif
#ifdef REMMINA_HAVE_VNC
    if (auto *page = currentVncPage()) {
        addVncSession(page->profile());
        return;
    }
#endif
#ifdef REMMINA_HAVE_RDP
    if (auto *page = currentRdpPage())
        addRdpSession(page->profile());
#endif
}

void SessionWindow::reconnectCurrent()
{
    if (auto *page = currentSshPage()) page->reconnect();
#ifdef REMMINA_HAVE_KIO
    else if (auto *page = currentSftpPage()) page->refresh();
#endif
#ifdef REMMINA_HAVE_VNC
    else if (auto *page = currentVncPage()) page->reconnect();
#endif
#ifdef REMMINA_HAVE_RDP
    else if (auto *page = currentRdpPage()) page->reconnect();
#endif
}
void SessionWindow::openCurrentSftp()
{
    if (m_splitFiles) {
        focusSplitPane(!m_filesFocused);
        return;
    }
    if (auto *page = currentSshPage()) page->openSftp();
#ifdef REMMINA_HAVE_KIO
    else if (auto *page = currentSftpPage()) {
        // A file-only connection is never implicitly promoted to a new SSH session.
        if (auto *ssh = matchingPage(page)) {
            rememberPair(ssh, page);
            m_tabs->setCurrentWidget(ssh);
        } else {
            page->refresh();
        }
    }
#endif
}
void SessionWindow::copyCurrent()
{
    if (auto *page = currentSshPage()) page->copy();
#ifdef REMMINA_HAVE_KIO
    else if (auto *page = currentSftpPage()) page->copySelected();
#endif
}
void SessionWindow::cutCurrent()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->cutSelected();
#endif
}
void SessionWindow::pasteCurrent()
{
    if (auto *page = currentSshPage()) page->paste();
#ifdef REMMINA_HAVE_KIO
    else if (auto *page = currentSftpPage()) page->pasteClipboard();
#endif
}
void SessionWindow::findCurrent()
{
    if (auto *page = currentSshPage()) page->find();
#ifdef REMMINA_HAVE_KIO
    else if (auto *page = currentSftpPage(); page && page->metaObject()->indexOfMethod("showFileFilter()") >= 0)
        QMetaObject::invokeMethod(page, "showFileFilter");
#endif
}
void SessionWindow::zoomInCurrent()
{
    if (auto *page = currentSshPage()) page->zoomIn();
}
void SessionWindow::zoomOutCurrent()
{
    if (auto *page = currentSshPage()) page->zoomOut();
}
void SessionWindow::toggleFullscreen()
{
    isFullScreen() ? showNormal() : showFullScreen();
}

void SessionWindow::sftpOpenCurrent()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->openSelectedItem();
#endif
}
void SessionWindow::sftpUploadFiles()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->uploadFiles();
#endif
}
void SessionWindow::sftpUploadFolder()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->uploadFolder();
#endif
}
void SessionWindow::sftpDownloadSelected()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->downloadSelected();
#endif
}
void SessionWindow::sftpCreateFolder()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->createFolder();
#endif
}
void SessionWindow::sftpRenameSelected()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->renameSelected();
#endif
}
void SessionWindow::sftpDeleteSelected()
{
#ifdef REMMINA_HAVE_KIO
    if (auto *page = currentSftpPage()) page->deleteSelected();
#endif
}
