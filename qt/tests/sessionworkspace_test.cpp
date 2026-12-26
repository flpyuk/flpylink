#include "sessionwindow.h"
#include "sshsessionpage.h"
#include "sshmonitor.h"
#include "sshmonitorpanel.h"
#include "remotetexteditor.h"
#include <QMessageBox>
#include <QPlainTextEdit>
#include "sftpsessionpage.h"
#include "sshdirectoryreport.h"

#include <qtermwidget.h>
#include <QDateTime>
#include <QLabel>

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QComboBox>
#include <QDir>
#include <QMouseEvent>
#include <QPushButton>
#include <QToolButton>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <cmath>
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QClipboard>
#include <QMenu>
#include <QPointer>
#include <QAbstractButton>
#include <QStandardItemModel>
#include <QStatusBar>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QCheckBox>
#include <QSettings>
#include <QToolBar>

// No real account, ssh executable, wallet, network or KIO worker. Consume the
// deferred initial listing with an empty endpoint and inject fixture rows.
class SftpPageListingTest {
public:
    static void setLocation(SftpSessionPage *page, const QUrl &url)
    {
        page->m_currentUrl = url;
        page->m_verifiedListing = url;
    }

    static void openDraft(SftpSessionPage *page)
    {
        page->textFileReady(QUrl(QStringLiteral("sftp://demo.invalid/www/preview.txt")),
                            nullptr, QByteArrayLiteral("fixture"), {});
    }

    static void seed(SftpSessionPage *page)
    {
        const auto host = page->m_profile.server;
        page->m_profile.server.clear();
        QCoreApplication::sendPostedEvents(page, QEvent::MetaCall);
        page->m_profile.server = host;
        page->m_currentUrl = QUrl(QStringLiteral("sftp://demo.invalid/www/"));
        page->m_currentUrl.setHost(page->m_profile.server);
        page->m_currentUrl.setUserName(page->m_profile.username);
        page->m_verifiedListing = page->m_currentUrl;
        page->m_address->setText(page->m_currentUrl.toString());
        page->appendDirectoryEntries({
            {QStringLiteral("assets"), true, 0, 1785816000},
            {QStringLiteral("images"), true, 0, 1785816120},
            {QStringLiteral("index.html"), false, 15021, 1785816180},
            {QStringLiteral("manifest.json"), false, 728, 1785816200},
            {QStringLiteral("robots.txt"), false, 82, 1785816110},
        });
        page->setListingLoading(false);
        page->updateActions();
    }
    static void snapshots(SftpSessionPage *page)
    {
        const auto now = QDateTime::currentMSecsSinceEpoch();
        auto save = [&](const QString &path, const QVector<SftpSessionPage::DirectoryEntry> &entries,
                        qint64 age = 0, bool direct = true) {
            auto url = page->m_currentUrl;
            url.setPath(path);
            page->m_directoryCache.insert(url.toString(QUrl::RemovePassword),
                                          {entries, now - age, direct});
        };
        save(QStringLiteral("/www/"), {
            {QStringLiteral("assets"), true, 0, 0, 0, false, true},
            {QStringLiteral("link"), true, 0, 0, 0, true, true},
            {QStringLiteral("alias"), true, 0, 0, 0, false, false},
            {QStringLiteral("old"), true, 0, 0, 0, false, true},
            {QStringLiteral("redirect"), true, 0, 0, 0, false, true},
            {QStringLiteral("duplicate"), true, 0, 0, 0, false, true},
            {QStringLiteral("duplicate"), true, 0, 0, 0, false, true},
        });
        const QVector<SftpSessionPage::DirectoryEntry> files{
            {QStringLiteral("logo.svg"), false, 1, 0, 0, false, true},
            {QStringLiteral("主题.css"), false, 6, 0, 0, false, true},
        };
        for (const auto &folder : {"assets", "link", "alias", "duplicate"})
            save(QStringLiteral("/www/") + QString::fromLatin1(folder), files);
        save(QStringLiteral("/www/link/deeper"), files);
        save(QStringLiteral("/www/old"), files, 16000);
        save(QStringLiteral("/www/redirect"), files, 0, false);
        save(QStringLiteral("/www2"), files);
    }

    static bool snapshotGuards(SftpSessionPage *page)
    {
        snapshots(page);
        const auto child = QStringLiteral("/www/assets");
        if (!page->directoryPreviewSummary(child).contains(QStringLiteral("logo.svg"))) return false;
        for (const auto &path : {"/www2", "/www/link", "/www/link/deeper", "/www/alias",
                                "/www/old", "/www/redirect", "/www/duplicate", "/www/../www/assets"})
            if (!page->directoryPreviewSummary(QString::fromLatin1(path)).isEmpty()) return false;
        page->m_address->setModified(true);
        const bool draft = !page->directoryPreviewRoot().isValid();
        page->m_address->setModified(false);
        const auto original = page->m_currentUrl;
        page->m_currentUrl.setHost(QStringLiteral("other.invalid"));
        page->m_verifiedListing = page->m_currentUrl;
        const bool wrongHost = !page->directoryPreviewRoot().isValid();
        page->m_currentUrl = page->m_verifiedListing = original;
        return draft && wrongHost;
    }

    static void expire(SftpSessionPage *page)
    {
        for (auto &entry : page->m_directoryCache) entry.savedAtMs -= 16000;
    }
};

static bool validReports()
{
    SshDirectoryReport parser(QStringLiteral("demo.invalid"));
    if (parser.feed(QStringLiteral("dev@demo.invalid:/www/assets $ \\033]7;file://demo.invalid/www/")))
        return false;
    if (parser.feed(QStringLiteral("\033]7;file://DEMO.invalid/www/%E8%B5%84%E6%BA%90%20files\033")))
        return false;
    if (parser.feed(QStringLiteral("\\")) != QStringLiteral("/www/资源 files")) return false;
    if (parser.feed(QStringLiteral("\033]7;file://demo.invalid/\007")) != QStringLiteral("/")) return false;
    for (const auto &uri : {
             "file:///www", "file://evil.invalid/www", "file://demo.invalid:22/www",
             "file://dev@demo.invalid/www", "file://demo.invalid/www?query", "file://demo.invalid/www#label",
             "https://demo.invalid/www", "sftp://demo.invalid/www", "file://demo.invalid//www",
             "file://demo.invalid/www/%2e%2E", "file://demo.invalid/www%2Fassets",
             "file://demo.invalid/www/%0A", "file://demo.invalid/www/%00", "file://demo.invalid/www/%FF",
             "file://demo.invalid/www/%E2%80%AE", "file://demo.invalid/www/%5c", "file://demo.invalid/www/%GG"}) {
        const auto report = parser.feed(QStringLiteral("\033]7;") + QString::fromLatin1(uri) + u'\007');
        if (!report || !report->isEmpty()) return false;
    }
    if (parser.feed(QStringLiteral("\033]0;\033]7;file://demo.invalid/www\007"))) return false;
    const auto tooLong = parser.feed(QStringLiteral("\033]7;file://demo.invalid/") +
                                     QString(14000, u'x') + u'\007');
    return tooLong && tooLong->isEmpty() &&
        parser.feed(QStringLiteral("\033]7;file://demo.invalid/www/assets\007")) == QStringLiteral("/www/assets");
}

static void settle(int delay = 30)
{
    QEventLoop loop;
    QTimer::singleShot(delay, &loop, &QEventLoop::quit);
    loop.exec();
}

static auto tabInfo(int index)
{
    return QJsonDocument::fromJson(SessionWindow::agentTabs().value(index).toUtf8()).object();
}

static void shortcut(int key)
{
    auto *target = QApplication::focusWidget();
    if (!target) return;
    QKeyEvent press(QEvent::KeyPress, key, Qt::ControlModifier | Qt::ShiftModifier);
    QApplication::sendEvent(target, &press);
    QKeyEvent release(QEvent::KeyRelease, key, Qt::ControlModifier | Qt::ShiftModifier);
    QApplication::sendEvent(target, &release);
}

int main(int argc, char **argv)
{
    if (!validReports()) return 44;
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 1;
    qputenv("HOME", scratch.path().toUtf8());
    qputenv("XDG_DATA_HOME", scratch.path().toUtf8());
    QDir().mkpath(scratch.filePath(QStringLiteral("config")));
    const auto kde = qEnvironmentVariable("FLPYLINK_TEST_WORKSPACE_KDEGLOBALS");
    if (!kde.isEmpty() && !QFile::copy(kde, scratch.filePath(QStringLiteral("config/kdeglobals"))))
        return 2;
    qputenv("XDG_CONFIG_HOME", scratch.filePath(QStringLiteral("config")).toUtf8());
    QFile local(scratch.filePath(QStringLiteral("ssh-fixture")));
    if (!local.open(QIODevice::WriteOnly)) return 3;
    local.write("#!/bin/sh\n"
                "if [ \"$1\" = -F ]; then\n"
                "  test -f \"$4\" || exit 1\n"
                "  cat <<'END'\n"
                "U 934500\nC 1100 720\nN 5500000 980000\nH 100\n"
                "L 1.27 0.81 0.75\nM 16777216 6291456\nD 104857600 32505856\n"
                "P 134 7300 9832 9 68608 S www-data nginx\n"
                "P 235 7500 2309 6 58364 S worker node\n"
                "P 178 7880 1460 2 40380 S cache redis-server\n"
                "P 221 9000 1200 3 77824 S postgres postgres\n"
                "END\n  exit 0\nfi\n"
                "test \"$1\" = -S && test \"$4\" = ControlMaster=yes || exit 1\n"
                "touch \"$2\"\n"
                "printf '\\033[1;36mFlpyLink\\033[0m  ·  Local workspace preview\\n\\n'\n"
                "printf '\\033[1;32mdev@demo\\033[0m:\\033[1;34m/www\\033[0m $ ls\\n'\n"
                "printf '\\033[1;34massets  images\\033[0m  index.html  manifest.json  robots.txt\\n\\n'\n"
                "printf '\\033[1;32mdev@demo\\033[0m:\\033[1;34m/www\\033[0m $ '\n"
                "while IFS= read -r line; do\n"
                "  if [ \"$line\" = 'cd assets' ]; then\n"
                "    printf '\\033]7;file://demo.invalid/www/assets\\007'\n"
                "    printf '\\033[1;32mdev@demo\\033[0m:\\033[1;34m/www/assets\\033[0m $ '\n"
                "  elif [ \"$line\" = 'fixture-end' ]; then exit 0\n"
                "  else touch \"$HOME/unexpected-input\"; fi\n"
                "done\n");
    local.close();
    if (!local.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return 4;
    qputenv("REMMINA_QT_SSH", local.fileName().toUtf8());
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
    if (qEnvironmentVariableIntValue("FLPYLINK_TEST_WORKSPACE_DARK")) {
        QPalette dark(QColor(48, 51, 56));
        dark.setColor(QPalette::Base, QColor(35, 38, 42));
        dark.setColor(QPalette::AlternateBase, QColor(56, 61, 68));
        dark.setColor(QPalette::Highlight, QColor(82, 166, 218));
        dark.setColor(QPalette::HighlightedText, Qt::black);
        app.setPalette(dark);
    }
    const int pointSize = qEnvironmentVariableIntValue("FLPYLINK_TEST_WORKSPACE_FONT_PT");
    if (pointSize > 0) {
        auto font = app.font();
        font.setPointSize(pointSize);
        app.setFont(font);
    }
    RemminaProfile profile;
    profile.name = QStringLiteral("开发环境");
    profile.server = QStringLiteral("demo.invalid");
    profile.protocol = QStringLiteral("SSH");
    profile.username = QStringLiteral("dev");
    SessionWindow::openSshSession(profile);
    QPointer<SessionWindow> window;
    for (auto *widget : app.topLevelWidgets())
        if (auto *candidate = qobject_cast<SessionWindow *>(widget))
            window = candidate;
    if (!window) return 5;
    const auto prefix = qEnvironmentVariable("FLPYLINK_TEST_WORKSPACE_SHOT_PREFIX");
    const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_WORKSPACE_WIDTH");
    const int height = qEnvironmentVariableIntValue("FLPYLINK_TEST_WORKSPACE_HEIGHT");
    window->resize(width > 0 ? width : 960, height > 0 ? height : 600);
    window->activateWindow();
    const auto capture = [&](const QString &name) {
        settle(prefix.isEmpty() ? 30 : 1350);
        return prefix.isEmpty() || window->grab().save(prefix + name + QStringLiteral(".png"));
    };
    auto *tabs = window->findChild<QTabWidget *>();
    auto *toggle = window->findChild<QAction *>(QStringLiteral("switchSessionPane"));
    auto *input = window->findChild<QAction *>(QStringLiteral("sessionInputStatus"));
    auto *find = window->findChild<QAction *>(QStringLiteral("findInSession"));
    auto *permission = window->findChild<QAction *>(QStringLiteral("allowAgentFileTransfer"));
    if (!tabs || !toggle || !input || !permission || !find || !input->isVisible()) return 6;
    auto *ssh = qobject_cast<SshSessionPage *>(tabs->currentWidget());
    if (!ssh || !capture(QStringLiteral("-ssh")) || !ssh->agentSessionRunning()) return 7;
    const auto sshId = ssh->agentSessionId();
    auto *perf = window->findChild<QAction *>("sshPerformance");
    auto *proc = window->findChild<QAction *>("sshProcesses");
    auto *ports = window->findChild<QAction *>("sshForwarding");
    auto *collapse = window->findChild<QAction *>("collapseSshPanels");
    auto *processTable = ssh->findChild<QTableView *>("processTable");
    auto *performance = ssh->findChild<SshPerformancePanel *>();
    auto *monitor = ssh->findChild<SshMonitor *>();
    if (!perf || !proc || !ports || !collapse || !processTable || !performance ||
        !monitor || perf->isChecked() || proc->isChecked() || ports->isChecked()) return 130;
    const auto pidBeforePanels = ssh->findChild<QTermWidget *>()->getShellPID();
    QJsonObject sample;
    const auto received = QObject::connect(monitor, &SshMonitor::snapshot,
                                           [&](const QJsonObject &data) { sample = data; });
    perf->trigger();
    proc->trigger();
    for (int i = 0; i < 80 && !sample.contains("processes"); ++i) settle(25);
    if (!performance->isVisible() || !processTable->isVisible() ||
        processTable->model()->rowCount() != 4 || !sample.contains("memUsed")) return 131;
    if (!prefix.isEmpty()) {
        for (int i = 0; i < 42; ++i) {
            sample.insert("cpu", 32 + 13 * std::sin(i*.46) + 7 * std::sin(i*.83));
            sample.insert("rxRate", 1024 * 1024 * (15 + 8 * std::sin(i*.51) + 4 * std::sin(i*.87)));
            sample.insert("txRate", 1024 * 1024 * (5 + 3 * std::sin(i*.42) + std::cos(i*.9)));
            performance->setSnapshot(sample);
        }
        if (!capture("-dashboard")) return 132;
    }
    ports->trigger();
    auto *portPane = ssh->findChild<QWidget *>("sshForwardPanel");
    if (!portPane || !portPane->isVisible() || !perf->isChecked() ||
        !proc->isChecked() || !ports->isChecked()) return 133;
    for (auto *name : {"performanceCollapse", "processCollapse", "forwardCollapse"}) {
        auto *button = ssh->findChild<QToolButton *>(name);
        if (!button || !button->isVisible()) return 134;
        button->click();
    }
    if (perf->isChecked() || proc->isChecked() || ports->isChecked() ||
        portPane->isVisible() || performance->isVisible() || processTable->isVisible()) return 135;
    proc->trigger();
    ports->trigger();
    collapse->trigger();
    if (proc->isChecked() || ports->isChecked() || collapse->isEnabled() ||
        ssh->findChild<QTermWidget *>()->getShellPID() != pidBeforePanels ||
        ssh->agentSessionId() != sshId) return 136;
    QObject::disconnect(received);
    ssh->setInputOwner(QStringLiteral("mcp"));
    if (!input->text().contains(QStringLiteral("AI"))) return 8;
    auto *appearance = window->findChild<QAction *>(QStringLiteral("editTerminalAppearance"));
    auto *resetZoom = window->findChild<QAction *>(QStringLiteral("terminalZoomReset"));
    auto *liveTerminal = ssh->findChild<QTermWidget *>();
    if (!appearance || !resetZoom || !appearance->isEnabled() || !liveTerminal) return 94;
    const auto pid = liveTerminal->getShellPID();
    const auto originalFont = liveTerminal->getTerminalFont();
    for (bool apply : {false, true}) {
        appearance->trigger();
        settle(90);
        QPointer<QDialog> dialog = ssh->findChild<QDialog *>(QStringLiteral("terminalAppearanceDialog"));
        if (!dialog || !dialog->isVisible()) return 95;
        auto *points = dialog->findChild<QComboBox *>(QStringLiteral("terminalPoints"));
        if (!points) return 96;
        points->setCurrentIndex(points->findData(12));
        if (liveTerminal->getTerminalFont() != originalFont || liveTerminal->getShellPID() != pid)
            return 97;
        if (apply) dialog->accept();
        else dialog->reject();
        settle();
        if (dialog || liveTerminal->getTerminalFont().pointSize() != (apply ? 12 : originalFont.pointSize()) ||
            TerminalAppearance::load().points != 10 || ssh->agentSessionId() != sshId ||
            ssh->inputOwner() != QStringLiteral("mcp") || liveTerminal->getShellPID() != pid ||
            QFile::exists(scratch.filePath(QStringLiteral("unexpected-input")))) return 98;
    }
    ssh->zoomIn();
    resetZoom->trigger();
    if (liveTerminal->getTerminalFont().pointSize() != 12) return 99;
    liveTerminal->setTerminalFont(originalFont);
    window->activateWindow();
    ssh->setInputOwner(QStringLiteral("user"));
    ssh->focusTerminal();
    settle();
    shortcut(Qt::Key_S);
    QPointer<SftpSessionPage> files = qobject_cast<SftpSessionPage *>(tabs->currentWidget());
    if (!files || tabs->count() != 2 || !permission->isVisible()) return 9;
    if (appearance->isEnabled() || resetZoom->isEnabled()) return 100;
    SftpPageListingTest::seed(files);
    if (!capture(QStringLiteral("-files"))) return 10;
    const auto original = files->agentTransferCandidate();
    const auto checkConsent = [&](const QUrl &url, const QString &shot, bool stress) {
        SftpPageListingTest::setLocation(files, url);
        bool dialogOk = false;
        QTimer inspect;
        inspect.setSingleShot(true);
        QObject::connect(&inspect, &QTimer::timeout, window, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            auto *remote = dialog->findChild<QLineEdit *>(QStringLiteral("agentFileTransferRemote"));
            auto *server = dialog->findChild<QLineEdit *>(QStringLiteral("agentFileTransferServer"));
            auto *localField = dialog->findChild<QLineEdit *>(QStringLiteral("agentFileTransferLocal"));
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            auto *ok = buttons ? buttons->button(QDialogButtonBox::Ok) : nullptr;
            dialogOk = remote && remote->isReadOnly() && remote->text() == url.path()
                && remote->height() >= remote->fontMetrics().height() && server && server->isReadOnly()
                && server->text().endsWith(url.host()) && !server->text().contains(QStringLiteral("private"))
                && localField && localField->text().isEmpty() && ok && !ok->isEnabled();
            if (dialogOk && stress) {
                remote->selectAll();
                dialogOk = remote->selectedText() == url.path();
                const int before = remote->width();
                dialog->resize(dialog->width() + 180, dialog->height());
                dialogOk = dialogOk && remote->width() > before;
                localField->setText(scratch.path());
                ok->click(); // The fixture HOME must never be accepted.
                dialogOk = dialogOk && dialog->isVisible() && !files->agentFileAccessAllowed();
                localField->setText(scratch.filePath(QStringLiteral("upload")));
                SftpPageListingTest::setLocation(files, original);
                ok->click(); // Candidate changed while open; never grant the new location.
                dialogOk = dialogOk && dialog->isVisible() && !files->agentFileAccessAllowed();
            }
            if (!prefix.isEmpty() && !dialog->grab().save(prefix + shot + QStringLiteral(".png")))
                dialogOk = false;
            dialog->reject();
        });
        inspect.start(40);
        permission->trigger();
        SftpPageListingTest::setLocation(files, original);
        window->activateWindow();
        settle();
        return dialogOk && !files->agentFileAccessAllowed();
    };
    if (!checkConsent(original, QStringLiteral("-consent"), false)) return 46;
    QUrl longUrl(QStringLiteral("sftp://private@demo.invalid/?private#private"));
    longUrl.setPath(QStringLiteral("/资料/") + QString(240, QLatin1Char('a')) + QStringLiteral("/public/"));
    QDir().mkpath(scratch.filePath(QStringLiteral("upload")));
    if (!checkConsent(longUrl, QStringLiteral("-consent-long"), true)) return 47;
    // Exercise the toolbar button, not just Ctrl+Shift+F10: the button used to
    // show its own "Menu >" wrapper before the actual session actions.
    auto *moreButton = window->findChild<QToolButton *>(QStringLiteral("sessionMore"));
    auto *menuAction = window->findChild<QAction *>(QStringLiteral("sessionWorkspaceMenu"));
    if (!moreButton || !menuAction || !menuAction->menu()) return 44;
    if (moreButton->isVisible()) {
        bool directPopup = false;
        QTimer inspect;
        inspect.setSingleShot(true);
        QObject::connect(&inspect, &QTimer::timeout, window, [&] {
            auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
            if (!menu) return;
            directPopup = menu == menuAction->menu() && !menu->actions().isEmpty()
                && menu->actions().constFirst()->text().startsWith(QStringLiteral("打开连接管理器"));
            if (!prefix.isEmpty() && !menu->grab().save(prefix + QStringLiteral("-menu.png")))
                directPopup = false;
            menu->close();
        });
        inspect.start(40);
        const QPoint pos = moreButton->rect().center();
        QMouseEvent press(QEvent::MouseButtonPress, pos, moreButton->mapToGlobal(pos),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(moreButton, &press);
        QMouseEvent release(QEvent::MouseButtonRelease, pos, moreButton->mapToGlobal(pos),
                            Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(moreButton, &release);
        settle(60);
        if (!directPopup) return 45;
    }
    window->activateWindow();
    settle();
    const auto fileId = tabInfo(1).value(QStringLiteral("tab_id")).toString();
    if (fileId.isEmpty() || fileId == sshId || files->agentFileAccessAllowed()) return 11;
    // A user can explicitly select the server root without an available LIST.
    SftpPageListingTest::setLocation(files, {});
    QTimer::singleShot(40, window, [&] {
        auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
        if (!dialog) return;
        auto *root = dialog->findChild<QCheckBox *>("agentUseServerRoot");
        auto *scope = dialog->findChild<QLineEdit *>("agentFileTransferLocal");
        auto *buttons = dialog->findChild<QDialogButtonBox *>();
        if (root && root->isVisible() && scope && buttons) {
            root->click();
            scope->setText(QStringLiteral("/"));
            buttons->button(QDialogButtonBox::Ok)->click();
        }
        if (dialog->isVisible()) dialog->reject();
    });
    permission->trigger();
    if (files->agentFileScope() != "/" || files->agentLocalScope() != "/" ||
        files->hasGlobalAiAccess() || !permission->iconText().contains(QStringLiteral("根目录")) ||
        !SessionWindow::revokeTabFileAccess(fileId)) return 120;
    SftpPageListingTest::setLocation(files, original);
    SessionWindow::applyGlobalAiAccess(true);
    const auto automatic = tabInfo(1);
    if (!automatic.value("file_agent_global").toBool() ||
        automatic.value("file_agent_remote_root") != "/" ||
        automatic.value("file_agent_local_root") != "/" ||
        !permission->iconText().contains(QStringLiteral("全局授权")) ||
        ssh->inputOwner() != QStringLiteral("user")) return 121;
    SessionWindow::applyGlobalAiAccess(false);
    if (files->agentFileAccessAllowed() || !files->agentLocalScope().isEmpty()) return 122;
    window->activateWindow();
    settle();
    if (files->metaObject()->indexOfMethod("showFileFilter()") >= 0) {
        if (!find->isEnabled()) return 12;
        auto *table = files->findChild<QTableView *>();
        if (!table) return 13;
        table->setFocus();
        shortcut(Qt::Key_F);
        settle();
        auto *field = qobject_cast<QLineEdit *>(app.focusWidget());
        if (!field || !files->isAncestorOf(field) || !field->isVisible()
            || field->objectName() != QStringLiteral("sftpNameFilter")) return 14;
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(field, &esc);
    }
    toggle->trigger();
    settle();
    if (tabs->currentWidget() != ssh || ssh->inputOwner() != QStringLiteral("user")) return 15;
    toggle->trigger();
    if (tabs->currentWidget() != files || tabs->count() != 2) return 16;
    QDir().mkpath(scratch.filePath(QStringLiteral("upload")));
    if (!files->setAgentTransferScope(files->agentTransferCandidate(), scratch.filePath(QStringLiteral("upload"))))
        return 17;
    toggle->trigger();
    if (!tabInfo(1).value(QStringLiteral("file_agent_allowed")).toBool()) return 18;
    auto *split = window->findChild<QAction *>(QStringLiteral("splitSession"));
    auto *area = window->findChild<QSplitter *>(QStringLiteral("sessionWorkspaceSplit"));
    auto *follow = window->findChild<QAction *>(QStringLiteral("followDirectoryPreview"));
    if (!follow || follow->isVisible() || follow->isChecked()) return 45;
    if (!split || !area || !split->isVisible() || split->isChecked()) return 24;
    split->trigger();
    if (!capture(QStringLiteral("-split")) || !split->isChecked()
        || area->count() != 2 || area->widget(1) != files || !ssh->isVisible()
        || !files->isVisible() || tabs->count() != 2 || files->agentLocalScope().isEmpty()) return 25;
    perf->trigger();
    ports->trigger();
    toggle->trigger();
    settle();
    if (!perf->isVisible() || !ports->isVisible() || !performance->isVisible() ||
        !portPane->isVisible() || !files->isVisible()) return 137;
    collapse->trigger();
    settle();
    if (split->isChecked() || !ssh->isVisible() || tabs->count()!=2 ||
        perf->isChecked() || ports->isChecked() || files->agentLocalScope().isEmpty()) return 138;
    split->trigger();
    settle();
    auto *columns = window->findChild<QAction *>(QStringLiteral("sessionSideBySide"));
    auto *grant = window->findChild<QAction *>(QStringLiteral("splitFileGrantStatus"));
    if (!columns || !columns->isVisible() || columns->isChecked() || !grant || !grant->isVisible() ||
        !grant->text().contains(QStringLiteral("已授权"))) return 61;
    const auto initialSize = window->size();
    window->resize(qMax(1160, window->fontMetrics().height() * 56), initialSize.height());
    settle();
    const auto grantRoot = files->agentLocalScope();
    auto *quick = window->findChild<QAction *>(QStringLiteral("sessionQuickSwitch"));
    if (!quick || !quick->isEnabled()) return 75;
    const auto paletteKey = [](QLineEdit *field, int key, Qt::KeyboardModifiers modifiers = Qt::NoModifier) {
        QKeyEvent press(QEvent::KeyPress, key, modifiers);
        QApplication::sendEvent(field, &press);
        settle();
    };
    const auto lookup = [window] {
        return window->findChild<QDialog *>(QStringLiteral("sessionPalette"));
    };
    shortcut(Qt::Key_P);
    settle();
    QPointer<QDialog> palette = lookup();
    if (!palette || !palette->isVisible()) return 76;
    auto *query = palette->findChild<QLineEdit *>(QStringLiteral("sessionPaletteFilter"));
    auto *matches = palette->findChild<QListWidget *>(QStringLiteral("sessionPaletteMatches"));
    auto *sections = palette->findChild<QTabBar *>(QStringLiteral("sessionPaletteSections"));
    auto *empty = palette->findChild<QLabel *>(QStringLiteral("sessionPaletteEmpty"));
    if (!query || !matches || !sections || sections->count() != 4 || matches->count() < 10 ||
        !empty || empty->isVisible() || !sections->tabText(1).contains(QLatin1Char('2'))) return 77;
    if (!prefix.isEmpty() && !palette->grab().save(prefix + QStringLiteral("-palette.png"))) return 78;
    query->setText(QStringLiteral("not-a-tab-name"));
    paletteKey(query, Qt::Key_Return);
    if (!palette || !palette->isVisible() || matches->count() != 0 || !empty->isVisible() ||
        !sections->tabText(0).contains(QLatin1Char('0'))) return 79;
    palette->resize(360, 300);
    query->setText(QStringLiteral("df 磁盘"));
    paletteKey(query, Qt::Key_Tab, Qt::ControlModifier);
    if (sections->currentIndex() != 1 || !empty->isVisible() || !empty->text().contains(QStringLiteral("全部")) ||
        !sections->accessibleTabName(3).contains(QLatin1Char('1')) || matches->count()) return 123;
    paletteKey(query, Qt::Key_Backtab, Qt::ControlModifier | Qt::ShiftModifier);
    if (sections->currentIndex() != 0 || empty->isVisible() || matches->count() != 1 ||
        matches->currentItem()->text() != QStringLiteral("df -h .") ||
        matches->viewport()->height() < matches->sizeHintForRow(0)) return 124;
    query->clear();
    sections->setCurrentIndex(1);
    paletteKey(query, Qt::Key_Down);
    if (matches->count() != 2 || matches->currentRow() != 1) return 80;
    query->setText(QStringLiteral("sftp 已授权"));
    if (matches->count() != 1) return 81;
    paletteKey(query, Qt::Key_Return);
    if (lookup() || !split->isChecked() || !permission->isVisible() ||
        files->agentLocalScope() != grantRoot || !files->isVisible()) return 82;
    quick->trigger();
    settle();
    palette = lookup();
    if (!palette) return 83;
    query = palette->findChild<QLineEdit *>();
    if (!query || palette->findChild<QTabBar *>()->count() != 3) return 84;
    query->setText(QStringLiteral("ssh 手动"));
    paletteKey(query, Qt::Key_Return);
    if (lookup() || !split->isChecked() || !grant->isVisible() || !input->isVisible()) return 85;
    // The offscreen clipboard is private to this process. Do not touch the
    // desktop clipboard if a developer runs this test interactively.
    if (QApplication::platformName() == QStringLiteral("offscreen")) {
        quick->trigger();
        settle();
        palette = lookup();
        if (!palette) return 86;
        query = palette->findChild<QLineEdit *>();
        if (!query) return 87;
        palette->findChild<QTabBar *>()->setCurrentIndex(3);
        if (!prefix.isEmpty() && !palette->grab().save(prefix + QStringLiteral("-snippets.png"))) return 88;
        query->setText(QStringLiteral("df 磁盘"));
        paletteKey(query, Qt::Key_Return);
        if (lookup() || QApplication::clipboard()->text() != QStringLiteral("df -h .") ||
            QFile::exists(scratch.filePath(QStringLiteral("unexpected-input")))) return 89;
        // Offscreen has no window manager to reactivate the dialog owner.
        window->activateWindow();
        settle();
    }
    window->statusBar()->clearMessage();
    const auto beforeId = tabInfo(1).value(QStringLiteral("tab_id"));
    columns->trigger();
    if (!capture(QStringLiteral("-columns")) || area->orientation() != Qt::Horizontal ||
        area->widget(0) != tabs || area->widget(1) != files || area->sizes().contains(0) ||
        tabInfo(1).value(QStringLiteral("tab_id")) != beforeId || files->agentLocalScope() != grantRoot ||
        ssh->inputOwner() != QStringLiteral("user")) return 62;
    window->resize(720, initialSize.height());
    settle();
    if (area->orientation() != Qt::Vertical || !columns->isChecked() || columns->isEnabled() ||
        area->widget(1) != files || files->agentLocalScope() != grantRoot) return 65;
    window->resize(qMax(1160, window->fontMetrics().height() * 56), initialSize.height());
    settle();
    if (area->orientation() != Qt::Horizontal || !columns->isChecked() || !columns->isEnabled()) return 66;
    grant->trigger();
    if (!permission->isVisible() || grant->isVisible() || files->agentLocalScope() != grantRoot) return 63;
    toggle->trigger();
    columns->trigger();
    if (area->orientation() != Qt::Vertical || !grant->isVisible() ||
        !ssh->isVisible() || !files->isVisible() || tabs->count() != 2) return 64;
    window->resize(initialSize);
    settle();
    auto *listing = files->findChild<QTableView *>();
    if (!listing || listing->viewport()->height() < listing->rowHeight(0)) return 43;
    if (!follow->isVisible() || follow->isChecked() || !SftpPageListingTest::snapshotGuards(files))
        return 46;
    auto *term = ssh->findChild<QTermWidget *>();
    if (!term) return 47;
    const auto originalTarget = files->agentTransferCandidate();
    const auto originalLocal = files->agentLocalScope();
    auto *table = files->findChild<QTableView *>();
    table->selectRow(2);
    const auto originalRow = table->currentIndex();
    follow->trigger();
    auto *preview = ssh->findChild<QWidget *>(QStringLiteral("sshDirectoryPreview"));
    if (!follow->isChecked() || !preview || !preview->isVisible()) return 48;
    auto *path = preview->findChild<QLabel *>(QStringLiteral("sshPreviewPath"));
    auto *summary = preview->findChild<QLabel *>(QStringLiteral("sshPreviewSummary"));
    if (!path || !summary || path->textFormat() != Qt::PlainText || summary->textFormat() != Qt::PlainText)
        return 49;
    term->receivedData(QStringLiteral("cd /www/assets\n^[]7;file://demo.invalid/www/assets^G"));
    settle(390);
    if (!path->text().contains(QStringLiteral("OSC 7"))) return 50;
    // Only the test writes this marker to the local fixture. No remote command.
    term->sendText(QStringLiteral("cd assets\n"));
    settle(470);
    if (path->text() != QStringLiteral("/www/assets") ||
        !summary->accessibleDescription().contains(QStringLiteral("logo.svg")) ||
        !summary->text().contains(QStringLiteral("文件页不变")) ||
        !capture(QStringLiteral("-preview"))) return 51;
    if (table->currentIndex() != originalRow || files->agentTransferCandidate() != originalTarget ||
        files->agentLocalScope() != originalLocal || files->agentFileScope() != originalTarget.path() ||
        QFile::exists(scratch.filePath(QStringLiteral("unexpected-input")))) return 52;
    SftpPageListingTest::expire(files);
    settle(390);
    if (path->text().contains(QStringLiteral("/www")) || summary->text().contains(QStringLiteral("logo.svg")) ||
        !summary->accessibleDescription().isEmpty())
        return 53;
    SftpPageListingTest::snapshots(files);
    term->receivedData(QStringLiteral("\033]7;file://demo.invalid/www/link\007"));
    settle(380);
    if (path->text().contains(QStringLiteral("/www"))) return 54;
    ssh->setInputOwner(QStringLiteral("shared"));
    if (follow->isChecked() || preview->isVisible()) return 63;
    follow->trigger();
    if (!follow->isChecked()) return 64;
    ssh->setInputOwner(QStringLiteral("mcp"));
    if (follow->isChecked() || follow->isVisible()) return 55;
    ssh->setInputOwner(QStringLiteral("user"));
    follow->trigger();
    if (!follow->isChecked()) return 56;
    table->clearSelection();
    if (tabInfo(1).value(QStringLiteral("tab_id")).toString() != fileId
        || tabInfo(0).value(QStringLiteral("tab_id")).toString() != sshId) return 26;
    tabs->tabBar()->moveTab(1, 0);
    if (tabInfo(0).value(QStringLiteral("tab_id")).toString() != fileId || !split->isChecked()) return 27;
    tabs->tabBar()->moveTab(0, 1);
    area->setSizes({area->height() / 3, area->height() * 2 / 3});
    settle();
    const auto sizes = area->sizes();
    shortcut(Qt::Key_S);
    settle();
    if (!permission->isVisible() || !files->isAncestorOf(app.focusWidget())) return 28;
    if (window->isActiveWindow() && (!tabInfo(1).value(QStringLiteral("active")).toBool()
            || tabInfo(0).value(QStringLiteral("active")).toBool()
            || !tabInfo(0).value(QStringLiteral("selected")).toBool())) return 36;
    if (files->metaObject()->indexOfMethod("showFileFilter()") >= 0) {
        shortcut(Qt::Key_F);
        settle();
        auto *field = qobject_cast<QLineEdit *>(app.focusWidget());
        if (!field || field->objectName() != QStringLiteral("sftpNameFilter")) return 37;
        QKeyEvent esc(QEvent::KeyPress, Qt::Key_Escape, Qt::NoModifier);
        QApplication::sendEvent(field, &esc);
    }
    shortcut(Qt::Key_S);
    settle();
    if (!input->isVisible() || !ssh->isAncestorOf(app.focusWidget())) return 29;
    split->trigger();
    if (area->count() != 1 || tabs->currentWidget() != ssh || tabs->widget(1) != files ||
        follow->isChecked() || follow->isVisible()) return 30;
    split->trigger();
    settle();
    if (qAbs(area->sizes().value(0) - sizes.value(0)) > 4 || follow->isChecked()) return 31;
    if (!SessionWindow::attachTab(fileId) || tabs->currentWidget() != files || area->count() != 1
        || !files->agentFileAccessAllowed() || split->isChecked()) return 32;
    split->trigger();
    settle();
    if (!split->isChecked() || !permission->isVisible() || area->widget(1) != files) return 33;
    split->trigger();
    if (tabs->currentWidget() != files || !files->agentFileAccessAllowed()) return 34;
    toggle->trigger();
    split->trigger();
    auto second = profile;
    second.server = QStringLiteral("other.invalid");
    second.name = QStringLiteral("独立环境");
    SessionWindow::openSshSession(second);
    // Even the exact same profile opened independently is never a preview source.
    QSettings().setValue(QStringLiteral("ai/globalAccess"), true);
    SessionWindow::openSftpSession(second);
    QSettings().setValue(QStringLiteral("ai/globalAccess"), false);
    auto *other = qobject_cast<SftpSessionPage *>(tabs->currentWidget());
    if (!other || other == files || tabs->count() != 4 || !other->hasGlobalAiAccess()) return 19;
    SessionWindow::applyGlobalAiAccess(false);
    if (other->agentFileAccessAllowed() || !files->agentFileAccessAllowed()) return 123;
    SftpPageListingTest::seed(other);
    const auto otherId = tabInfo(tabs->currentIndex()).value(QStringLiteral("tab_id")).toString();
    if (!other->setAgentTransferScope(other->agentTransferCandidate(), scratch.filePath(QStringLiteral("upload"))))
        return 90;
    if (!SessionWindow::attachTab(fileId) || tabs->currentWidget() != files) return 20;
    // Revoking from Activity Sessions addresses the background file tab by
    // stable identity, not the current pane, and cannot grant anything.
    if (SessionWindow::revokeTabFileAccess(sshId) || SessionWindow::revokeTabFileAccess(QString())
        || !SessionWindow::revokeTabFileAccess(otherId) || SessionWindow::revokeTabFileAccess(otherId)
        || other->agentFileAccessAllowed() || !other->agentLocalScope().isEmpty()
        || files->agentLocalScope() != grantRoot || !files->agentFileAccessAllowed()
        || tabs->currentWidget() != files) return 91;
    toggle->trigger();
    if (tabs->currentWidget() != ssh || split->isChecked()) return 21;
    split->trigger();
    SftpPageListingTest::openDraft(files);
    auto *draft = files->findChild<RemoteTextEditor *>();
    if (!draft || !files->hasTextEditors()) return 70;
    auto *text = draft->findChild<QPlainTextEdit *>(QStringLiteral("remoteText"));
    if (!text) return 71;
    text->insertPlainText(QStringLiteral("unsaved"));
    if (!draft->pending() || SessionWindow::closeTabById(fileId)) return 72;
    const auto answer = [](QMessageBox::ButtonRole role) {
        QTimer::singleShot(0, [role] {
            auto *box = qobject_cast<QMessageBox *>(QApplication::activeModalWidget());
            if (!box || box->objectName() != QStringLiteral("confirmDiscardRemoteText")) qFatal("missing prompt");
            for (auto *button : box->buttons())
                if (box->buttonRole(button) == role) return button->click();
            qFatal("missing answer");
        });
    };
    answer(QMessageBox::RejectRole);
    if (window->close() || !files || !files->hasTextEditors() || !draft->pending()) return 73;
    answer(QMessageBox::DestructiveRole);
    if (!draft->close() || files->hasTextEditors()) return 74;
    window->activateWindow();
    settle();
    if (!split->isChecked() || !SessionWindow::closeTabById(fileId)
        || area->count() != 1 || tabs->currentWidget() != ssh || split->isChecked()) return 35;
    if (files && files->agentFileAccessAllowed()) return 22;
    // Closing just the terminal leaves its paired file tab independent.
    tabs->setCurrentWidget(other);
    split->trigger();
    if (!split->isChecked() || !other->isVisible() || follow->isVisible() || follow->isChecked()) return 38;
    auto *pairedTerminal = qobject_cast<SshSessionPage *>(tabs->currentWidget());
    if (!pairedTerminal || !SessionWindow::closeTabById(pairedTerminal->agentSessionId())) return 39;
    if (tabs->indexOf(other) < 0 || split->isChecked() || other->agentFileAccessAllowed()) return 40;
    tabs->setCurrentWidget(other);
    if (split->isVisible()) return 41;
    tabs->setCurrentWidget(ssh);
    settle();
    shortcut(Qt::Key_F10);
    settle();
    auto *menu = qobject_cast<QMenu *>(QApplication::activePopupWidget());
    if (!menu || menu->actions().isEmpty()) return 42;
    menu->hide();
    // Fresh file tab without a transfer grant. Switching, disconnecting and
    // reconnecting must not resurrect a preview or grant access.
    split->trigger();
    auto *ungranted = qobject_cast<SftpSessionPage *>(area->widget(1));
    if (!ungranted || !follow->isVisible() || follow->isChecked()) return 57;
    SftpPageListingTest::seed(ungranted);
    SessionWindow::applyGlobalAiAccess(true);
    if (!grant->text().contains(QStringLiteral("全局授权")) || !grant->toolTip().contains(grant->text()))
        return 125;
    SessionWindow::applyGlobalAiAccess(false);
    if (!grant->text().contains(QStringLiteral("未授权"))) return 126;
    SftpPageListingTest::snapshots(ungranted);
    follow->trigger();
    term->receivedData(QStringLiteral("\033]7;file://demo.invalid/www/assets\007"));
    settle(390);
    if (!follow->isChecked() || ungranted->agentFileAccessAllowed()) return 58;
    tabs->setCurrentWidget(other);
    if (follow->isChecked() || follow->isVisible()) return 59;
    tabs->setCurrentWidget(ssh);
    split->trigger();
    follow->trigger();
    if (!follow->isChecked()) return 60;
    term->sendText(QStringLiteral("fixture-end\n"));
    settle(660);
    if (follow->isChecked() || follow->isVisible() || ungranted->agentFileAccessAllowed() ||
        ssh->agentSessionRunning()) return 61;
    ssh->reconnect();
    settle(130);
    if (follow->isVisible() || follow->isChecked() || ungranted->agentFileAccessAllowed() ||
        QFile::exists(scratch.filePath(QStringLiteral("unexpected-input")))) return 62;
    window->close();
    // Reopening now must not reuse a session window awaiting deferred deletion.
    SessionWindow::openSshSession(profile);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    const auto reopened = SessionWindow::agentTabs();
    if (reopened.size() != 1) return 139;
    const auto reopenedId = QJsonDocument::fromJson(reopened.first().toUtf8()).object()["tab_id"].toString();
    if (reopenedId.isEmpty() || reopenedId == sshId || !SessionWindow::closeTabById(reopenedId)) return 140;
    settle(220);
    return SessionWindow::agentTabs().isEmpty() ? 0 : 23;
}
