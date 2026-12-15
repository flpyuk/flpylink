#include "sessionwindow.h"
#include "sshsessionpage.h"
#include "sftpsessionpage.h"

#include <QAction>
#include <QApplication>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QMouseEvent>
#include <QPushButton>
#include <QToolButton>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QPointer>
#include <QStandardItemModel>
#include <QSplitter>
#include <QTabBar>
#include <QTabWidget>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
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

    static void seed(SftpSessionPage *page)
    {
        const auto host = page->m_profile.server;
        page->m_profile.server.clear();
        QCoreApplication::sendPostedEvents(page, QEvent::MetaCall);
        page->m_profile.server = host;
        page->m_currentUrl = QUrl(QStringLiteral("sftp://demo.invalid/www/"));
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
};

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
                "printf '\\033[1;36mFlpyLink\\033[0m  ·  Local workspace preview\\n\\n'\n"
                "printf '\\033[1;32mdev@demo\\033[0m:\\033[1;34m/www\\033[0m $ ls\\n'\n"
                "printf '\\033[1;34massets  images\\033[0m  index.html  manifest.json  robots.txt\\n\\n'\n"
                "printf '\\033[1;32mdev@demo\\033[0m:\\033[1;34m/www\\033[0m $ '\n"
                "exec /bin/cat\n");
    local.close();
    if (!local.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner)) return 4;
    qputenv("REMMINA_QT_SSH", local.fileName().toUtf8());
    QApplication app(argc, argv);
    app.setQuitOnLastWindowClosed(false);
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
    ssh->setInputOwner(QStringLiteral("mcp"));
    if (!input->text().contains(QStringLiteral("AI"))) return 8;
    ssh->setInputOwner(QStringLiteral("user"));
    ssh->focusTerminal();
    shortcut(Qt::Key_S);
    QPointer<SftpSessionPage> files = qobject_cast<SftpSessionPage *>(tabs->currentWidget());
    if (!files || tabs->count() != 2 || !permission->isVisible()) return 9;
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
    if (!split || !area || !split->isVisible() || split->isChecked()) return 24;
    split->trigger();
    if (!capture(QStringLiteral("-split")) || !split->isChecked()
        || area->count() != 2 || area->widget(1) != files || !ssh->isVisible()
        || !files->isVisible() || tabs->count() != 2 || files->agentLocalScope().isEmpty()) return 25;
    auto *listing = files->findChild<QTableView *>();
    if (!listing || listing->viewport()->height() < listing->rowHeight(0)) return 43;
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
    if (area->count() != 1 || tabs->currentWidget() != ssh || tabs->widget(1) != files) return 30;
    split->trigger();
    settle();
    if (qAbs(area->sizes().value(0) - sizes.value(0)) > 4) return 31;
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
    toggle->trigger();
    auto *other = qobject_cast<SftpSessionPage *>(tabs->currentWidget());
    if (!other || other == files || tabs->count() != 4 || other->agentFileAccessAllowed()) return 19;
    SftpPageListingTest::seed(other);
    if (!SessionWindow::attachTab(fileId) || tabs->currentWidget() != files) return 20;
    toggle->trigger();
    if (tabs->currentWidget() != ssh || split->isChecked()) return 21;
    split->trigger();
    if (!split->isChecked() || !SessionWindow::closeTabById(fileId)
        || area->count() != 1 || tabs->currentWidget() != ssh || split->isChecked()) return 35;
    if (files && files->agentFileAccessAllowed()) return 22;
    // Closing just the terminal leaves its paired file tab independent.
    tabs->setCurrentWidget(other);
    split->trigger();
    if (!split->isChecked() || !other->isVisible()) return 38;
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
    window->close();
    settle(220);
    return SessionWindow::agentTabs().isEmpty() ? 0 : 23;
}
