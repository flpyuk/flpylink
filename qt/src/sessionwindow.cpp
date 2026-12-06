#include "sessionwindow.h"

#include "preferencesdocument.h"
#include "sshsessionpage.h"
#include "sessionmanager.h"
#include <QJsonDocument>
#ifdef REMMINA_HAVE_KIO
#include "sftpsessionpage.h"
#endif
#ifdef REMMINA_HAVE_VNC
#include "vncsessionpage.h"
#endif
#ifdef REMMINA_HAVE_RDP
#include "rdpsessionpage.h"
#endif

#include <QAction>
#include <QApplication>
#include <QContextMenuEvent>
#include <QHash>
#include <QIcon>
#include <QKeySequence>
#include <QMenu>
#include <QMenuBar>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPointer>
#include <QStatusBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTimer>

namespace {
QHash<QString, QPointer<SessionWindow>> &sessionWindows()
{
    static QHash<QString, QPointer<SessionWindow>> windows;
    return windows;
}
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
void SessionWindow::openSshSession(const RemminaProfile &profile)
{
    PreferencesDocument preferences;
    preferences.load();
    const int tabMode = preferences.integerValue(QStringLiteral("tab_mode"), 0);
    const QString key = registryKeyFor(profile, tabMode);

    SessionWindow *window = nullptr;
    if (!key.isEmpty())
        window = sessionWindows().value(key);
    if (!window) {
        window = new SessionWindow(key);
        if (!key.isEmpty())
            sessionWindows().insert(key, window);
    }

    window->addSshSession(profile);
    window->show();
    if (window->isMinimized())
        window->showNormal();
    window->raise();
    window->activateWindow();
}

#ifdef REMMINA_HAVE_KIO
void SessionWindow::openSftpSession(const RemminaProfile &profile)
{
    PreferencesDocument preferences;
    preferences.load();
    const int tabMode = preferences.integerValue(QStringLiteral("tab_mode"), 0);
    RemminaProfile routed = profile;
    routed.protocol = profile.protocol.compare(QStringLiteral("FTP"), Qt::CaseInsensitive) == 0
        ? QStringLiteral("FTP") : QStringLiteral("SFTP");
    const QString key = registryKeyFor(routed, tabMode);

    SessionWindow *window = nullptr;
    if (!key.isEmpty()) window = sessionWindows().value(key);
    if (!window) {
        window = new SessionWindow(key);
        if (!key.isEmpty()) sessionWindows().insert(key, window);
    }
    window->addSftpSession(profile);
    window->show();
    if (window->isMinimized()) window->showNormal();
    window->raise();
    window->activateWindow();
}
#else
void SessionWindow::openSftpSession(const RemminaProfile &) {}
#endif

#ifdef REMMINA_HAVE_VNC
void SessionWindow::openVncSession(const RemminaProfile &profile)
{
    PreferencesDocument preferences;
    preferences.load();
    const int tabMode = preferences.integerValue(QStringLiteral("tab_mode"), 0);
    const QString key = registryKeyFor(profile, tabMode);
    SessionWindow *window = key.isEmpty() ? nullptr : sessionWindows().value(key);
    if (!window) {
        window = new SessionWindow(key);
        if (!key.isEmpty()) sessionWindows().insert(key, window);
    }
    window->addVncSession(profile);
    window->show();
    if (window->isMinimized()) window->showNormal();
    window->raise();
    window->activateWindow();
}
#else
void SessionWindow::openVncSession(const RemminaProfile &) {}
#endif

#ifdef REMMINA_HAVE_RDP
void SessionWindow::openRdpSession(const RemminaProfile &profile)
{
    PreferencesDocument preferences;
    preferences.load();
    const int tabMode = preferences.integerValue(QStringLiteral("tab_mode"), 0);
    const QString key = registryKeyFor(profile, tabMode);
    SessionWindow *window = key.isEmpty() ? nullptr : sessionWindows().value(key);
    if (!window) {
        window = new SessionWindow(key);
        if (!key.isEmpty()) sessionWindows().insert(key, window);
    }
    window->addRdpSession(profile);
    window->show();
    if (window->isMinimized()) window->showNormal();
    window->raise();
    window->activateWindow();
}
#else
void SessionWindow::openRdpSession(const RemminaProfile &) {}
#endif

QString SessionWindow::openAgentSshSession(const RemminaProfile &profile, const QStringList &arguments,
                                           const QStringList &environment, const QString &executable)
{
    // Do not steal focus or create a visible window. The user can attach from
    // the main session manager; it is the very same QTermWidget and SSH process.
    PreferencesDocument preferences;
    preferences.load();
    const QString key = registryKeyFor(profile, preferences.integerValue(QStringLiteral("tab_mode"), 0));
    SessionWindow *window = key.isEmpty() ? nullptr : sessionWindows().value(key);
    if (!window) {
        window = new SessionWindow(key);
        if (!key.isEmpty()) sessionWindows().insert(key, window);
    }
    return window->addSshSession(profile, arguments, environment, executable, false);
}

QStringList SessionWindow::agentSshSessions()
{
    QStringList result;
    for (const auto &entry : SessionManager::instance().all()) {
        auto *window = entry.window.data();
        auto *page = entry.page.data();
        if (!window || !page) continue;
        const int index = window->m_tabs->indexOf(page);
        if (index < 0) continue;
        const bool active = window->isActiveWindow() && window->m_tabs->currentIndex() == index;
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
    return entry.page ? entry.page->visibleTerminalText() : QString();
}

bool SessionWindow::agentSshSendText(const QString &id, const QString &text)
{
    const auto entry = SessionManager::instance().find(id);
    return entry.page && entry.page->sendAgentText(text);
}

bool SessionWindow::agentSshSendKey(const QString &id, const QString &key)
{
    const auto entry = SessionManager::instance().find(id);
    return entry.page && entry.page->sendAgentKey(key);
}

QString SessionWindow::agentSshRead(const QString &id, qint64 offset)
{
    const auto entry = SessionManager::instance().find(id);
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
    : QMainWindow(parent), m_registryKey(std::move(registryKey))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowIcon(QIcon::fromTheme(QStringLiteral("org.remmina.Remmina")));
    resize(1100, 760);
    m_tabs = new QTabWidget(this);
    m_tabs->setTabsClosable(true);
    m_tabs->setMovable(true);
    m_tabs->setDocumentMode(true);
    m_tabs->setElideMode(Qt::ElideRight);
    m_tabs->tabBar()->installEventFilter(this);
    setCentralWidget(m_tabs);
    setupMenus();

    connect(m_tabs, &QTabWidget::tabCloseRequested, this, &SessionWindow::closeTab);
    connect(m_tabs, &QTabWidget::currentChanged, this, [this] {
        updateWindowTitle();
        if (m_fileMenu) m_fileMenu->setEnabled(currentSftpPage() != nullptr);
        if (auto *page = currentSshPage())
            QTimer::singleShot(0, page, &SshSessionPage::focusTerminal);
    });
    connect(this, &QObject::destroyed, this, [key = m_registryKey] {
        if (!key.isEmpty())
            sessionWindows().remove(key);
    });
    updateWindowTitle();
}

bool SessionWindow::eventFilter(QObject *watched, QEvent *event)
{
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
                                                 tr("Duplicate Tab"));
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
                                     QStringList environment, QString executable, bool select)
{
    auto *page = new SshSessionPage(profile, m_tabs, std::move(arguments), std::move(environment), std::move(executable));
    const QString id = page->agentSessionId();
    SessionManager::instance().add(id, this, page);
    connect(page, &QObject::destroyed, [id] { SessionManager::instance().remove(id); });
    const int index = m_tabs->addTab(page, QIcon::fromTheme(QStringLiteral("utilities-terminal")),
                                     (page->agentOrigin() ? QStringLiteral("[AI] ") : QString()) + page->displayName());
    if (select) m_tabs->setCurrentIndex(index);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &SshSessionPage::displayTitleChanged, this,
            [this, page](const QString &title) {
        const int tab = m_tabs->indexOf(page);
        if (tab >= 0)
            m_tabs->setTabToolTip(tab, title);
        if (page == currentSshPage())
            updateWindowTitle();
    });
    connect(page, &SshSessionPage::statusChanged, this,
            [this, page](const QString &status) {
        if (page == currentSshPage())
            statusBar()->showMessage(status);
    });
    connect(page, &SshSessionPage::duplicateRequested, this,
            [this](const RemminaProfile &requested) { addSshSession(requested); });
#ifdef REMMINA_HAVE_KIO
    connect(page, &SshSessionPage::sftpRequested, this,
            [this](const RemminaProfile &requested) { addSftpSession(requested); });
#endif
    updateWindowTitle();
    return id;
}

#ifdef REMMINA_HAVE_KIO
void SessionWindow::addSftpSession(const RemminaProfile &profile, bool allowDuplicate)
{
    if (!allowDuplicate) {
        for (int i = 0; i < m_tabs->count(); ++i) {
            if (auto *existing = qobject_cast<SftpSessionPage *>(m_tabs->widget(i))) {
                if (existing->profile().filePath == profile.filePath) {
                    m_tabs->setCurrentIndex(i);
                    return;
                }
            }
        }
    }
    auto *page = new SftpSessionPage(profile, m_tabs);
    const int index = m_tabs->addTab(page, QIcon::fromTheme(QStringLiteral("folder-remote")),
                                     page->displayName());
    m_tabs->setCurrentIndex(index);
    if (m_fileMenu) m_fileMenu->setEnabled(true);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &SftpSessionPage::statusChanged, this,
            [this, page](const QString &status) {
        if (page == currentSftpPage()) statusBar()->showMessage(status);
    });
    updateWindowTitle();
}
#else
void SessionWindow::addSftpSession(const RemminaProfile &, bool) {}
#endif

#ifdef REMMINA_HAVE_VNC
void SessionWindow::addVncSession(const RemminaProfile &profile)
{
    auto *page = new VncSessionPage(profile, m_tabs);
    const int index = m_tabs->addTab(page, QIcon::fromTheme(QStringLiteral("preferences-desktop-display")),
                                     page->displayName());
    m_tabs->setCurrentIndex(index);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &VncSessionPage::statusChanged, this, [this, page](const QString &status) {
        if (page == currentVncPage()) statusBar()->showMessage(status);
    });
    updateWindowTitle();
}
#else
void SessionWindow::addVncSession(const RemminaProfile &) {}
#endif

#ifdef REMMINA_HAVE_RDP
void SessionWindow::addRdpSession(const RemminaProfile &profile)
{
    auto *page = new RdpSessionPage(profile, m_tabs);
    const int index = m_tabs->addTab(page, QIcon::fromTheme(QStringLiteral("computer")),
                                     page->displayName());
    m_tabs->setCurrentIndex(index);
    m_tabs->setTabToolTip(index, profile.server);
    connect(page, &RdpSessionPage::statusChanged, this, [this, page](const QString &status) {
        if (page == currentRdpPage()) statusBar()->showMessage(status);
    });
    updateWindowTitle();
}
#else
void SessionWindow::addRdpSession(const RemminaProfile &) {}
#endif

SshSessionPage *SessionWindow::currentSshPage() const
{
    return qobject_cast<SshSessionPage *>(m_tabs ? m_tabs->currentWidget() : nullptr);
}

SftpSessionPage *SessionWindow::currentSftpPage() const
{
#ifdef REMMINA_HAVE_KIO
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
    if (auto *page = currentSshPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — RemminaQt"));
#ifdef REMMINA_HAVE_KIO
    } else if (auto *page = currentSftpPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — RemminaQt"));
#endif
#ifdef REMMINA_HAVE_VNC
    } else if (auto *page = currentVncPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — RemminaQt"));
#endif
#ifdef REMMINA_HAVE_RDP
    } else if (auto *page = currentRdpPage()) {
        setWindowTitle(page->displayName() + QStringLiteral(" — RemminaQt"));
#endif
    } else {
        setWindowTitle(tr("RemminaQt 会话"));
    }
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
    connect(m_fileMenu->addAction(QIcon::fromTheme("view-refresh"), tr("刷新")),
            &QAction::triggered, this, &SessionWindow::reconnectCurrent);
    m_fileMenu->setEnabled(false);
    auto *sessionMenu = menuBar()->addMenu(tr("会话(&S)"));
    auto *manager = sessionMenu->addAction(QIcon::fromTheme("network-server"), tr("打开连接管理器…"));
    manager->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+N")));
    connect(manager, &QAction::triggered, this, &SessionWindow::showConnectionManager);
    auto *live = sessionMenu->addAction(QIcon::fromTheme("view-list-details"), tr("活动 SSH 会话…"));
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
    auto *reconnect = sessionMenu->addAction(QIcon::fromTheme("view-refresh"), tr("重新连接"));
    reconnect->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+R")));
    connect(reconnect, &QAction::triggered, this, &SessionWindow::reconnectCurrent);
    auto *sftp = sessionMenu->addAction(QIcon::fromTheme("folder-remote"), tr("打开远程文件"));
    sftp->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+S")));
    connect(sftp, &QAction::triggered, this, &SessionWindow::openCurrentSftp);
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
    paste->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    connect(paste, &QAction::triggered, this, &SessionWindow::pasteCurrent);
    auto *find = editMenu->addAction(QIcon::fromTheme("edit-find"), tr("查找…"));
    find->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    connect(find, &QAction::triggered, this, &SessionWindow::findCurrent);

    auto *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    auto *zoomIn = viewMenu->addAction(QIcon::fromTheme("zoom-in"), tr("放大字体"));
    zoomIn->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+=")));
    connect(zoomIn, &QAction::triggered, this, &SessionWindow::zoomInCurrent);
    auto *zoomOut = viewMenu->addAction(QIcon::fromTheme("zoom-out"), tr("缩小字体"));
    zoomOut->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+-")));
    connect(zoomOut, &QAction::triggered, this, &SessionWindow::zoomOutCurrent);
    viewMenu->addSeparator();
    auto *fullscreen = viewMenu->addAction(QIcon::fromTheme("view-fullscreen"), tr("全屏"));
    fullscreen->setShortcut(Qt::Key_F11);
    connect(fullscreen, &QAction::triggered, this, &SessionWindow::toggleFullscreen);
}
void SessionWindow::closeCurrentTab()
{
    if (m_tabs && m_tabs->currentIndex() >= 0)
        closeTab(m_tabs->currentIndex());
}

void SessionWindow::closeTab(int index)
{
    QWidget *page = m_tabs->widget(index);
    if (!page)
        return;
    if (auto *ssh = qobject_cast<SshSessionPage *>(page))
        SessionManager::instance().remove(ssh->agentSessionId());
    m_tabs->removeTab(index);
    page->deleteLater();
    if (m_tabs->count() == 0)
        close();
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
    if (auto *page = currentSshPage()) page->openSftp();
#ifdef REMMINA_HAVE_KIO
    else if (auto *page = currentSftpPage()) page->refresh();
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
