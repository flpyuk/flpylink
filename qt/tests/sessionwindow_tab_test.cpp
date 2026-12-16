#include "sessionwindow.h"
#include "dialogfixture.h"
#include "preferencesdocument.h"
#include <QFileInfo>
#include "sshsessionpage.h"

#include <QAction>
#include <QApplication>
#include <QKeySequence>
#include <QJsonDocument>
#include <QJsonObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QMouseEvent>
#include <QPointer>
#include <QTabBar>
#include <QTabWidget>
#include <QTextStream>
#include <QThread>

#include <qtermwidget.h>


static int counterLines(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly | QIODevice::Text))
        return 0;
    int lines = 0;
    while (!file.atEnd()) {
        file.readLine();
        ++lines;
    }
    return lines;
}

static bool waitForCounter(const QString &path, int expected)
{
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        if (counterLines(path) >= expected)
            return true;
        QThread::msleep(10);
    }
    return false;
}

static bool waitForTerminalStop(SshSessionPage *page)
{
    auto *terminal = page ? page->findChild<QTermWidget *>() : nullptr;
    if (!terminal)
        return false;
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 2000) {
        QCoreApplication::processEvents();
        if (terminal->getShellPID() <= 0)
            return true;
        QThread::msleep(10);
    }
    return false;
}

int main(int argc, char **argv)
{
    QTemporaryDir home;
    if (!home.isValid()) return 1;
    DialogFixture::isolate(home);
    const QString configRoot = home.path();
    const QString sshCounter = configRoot + QStringLiteral("/ssh-runs.txt");
    const QString fakeSsh = configRoot + QStringLiteral("/fake-ssh.sh");
    QFile fakeSshFile(fakeSsh);
    if (!fakeSshFile.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream(&fakeSshFile) << "#!/bin/sh\nprintf 'run\n' >> \"$REMMINA_QT_TEST_COUNTER\"\n";
    fakeSshFile.close();
    QFile::setPermissions(fakeSsh, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    qputenv("REMMINA_QT_SSH", fakeSsh.toUtf8());
    qputenv("REMMINA_QT_TEST_COUNTER", sshCounter.toUtf8());

    QApplication app(argc, argv);
    QFile pref(PreferencesDocument::defaultPath());
    const QString relative = QDir(configRoot).relativeFilePath(pref.fileName());
    if (QDir::isAbsolutePath(relative) || relative.startsWith(QStringLiteral("../")) ||
        !QDir().mkpath(QFileInfo(pref).absolutePath()) ||
        !pref.open(QIODevice::WriteOnly | QIODevice::NewOnly | QIODevice::Text))
        return 1;
    QTextStream(&pref) << "[remmina_pref]\ntab_mode=0\n";
    pref.close();

    RemminaProfile first;
    first.name = QStringLiteral("First");
    first.group = QStringLiteral("Same Group");
    first.protocol = QStringLiteral("SSH");
    first.server = QStringLiteral("one.invalid");
    RemminaProfile second = first;
    second.name = QStringLiteral("Second");
    second.server = QStringLiteral("two.invalid");

    SessionWindow::openSshSession(first);
    SessionWindow::openSshSession(second);
    QCoreApplication::processEvents();
    const bool initialSshRuns = waitForCounter(sshCounter, 2);

    int sessionWindowCount = 0;
    int initialTabCount = -1;
    int clonedTabCount = -1;
    int middleClosedTabCount = -1;
    bool terminalDisplayFound = false;
    bool terminalDropDisabled = false;
    bool terminalContextMenu = false;
    bool noPlainCtrlWindowShortcuts = true;
    bool closeShortcutIsShifted = false;
    bool findShortcutIsShifted = false;
    bool managerActionFound = false;
    bool cloneActionFound = false;
    bool focusFollowedSelectedTab = false;
    bool cloneStartedNewSsh = false;
    bool reconnectStartedNewSsh = false;
    bool orderedTabSnapshot = false;
    bool activityBadgeFollowedTab = false;
    bool closedTabRemoved = false;

    QList<QPointer<SessionWindow>> windows;
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        if (auto *window = qobject_cast<SessionWindow *>(widget))
            windows.append(QPointer<SessionWindow>(window));
    }
    sessionWindowCount = windows.size();

    for (const QPointer<SessionWindow> &guard : windows) {
        if (auto *window = guard.data()) {
            auto *tabs = window->findChild<QTabWidget *>();
            if (tabs)
                initialTabCount = tabs->count();
            QAction *cloneAction = nullptr;
            for (QAction *action : window->findChildren<QAction *>()) {
                const QKeySequence shortcut = action->shortcut();
                if (!shortcut.isEmpty()) {
                    const auto modifiers = shortcut[0].keyboardModifiers();
                    if (modifiers.testFlag(Qt::ControlModifier) &&
                        !modifiers.testFlag(Qt::ShiftModifier))
                        noPlainCtrlWindowShortcuts = false;
                }
                if (action->text().contains(QStringLiteral("关闭当前标签页")))
                    closeShortcutIsShifted = shortcut == QKeySequence(QStringLiteral("Ctrl+Shift+W"));
                if (action->text().contains(QStringLiteral("查找")))
                    findShortcutIsShifted = shortcut == QKeySequence(QStringLiteral("Ctrl+Shift+F"));
                if (action->text().contains(QStringLiteral("打开连接管理器")))
                    managerActionFound = true;
                if (action->text().contains(QStringLiteral("克隆当前会话"))) {
                    cloneActionFound = true;
                    cloneAction = action;
                }
            }
            for (QWidget *child : window->findChildren<QWidget *>()) {
                const QString className = QString::fromLatin1(child->metaObject()->className());
                if (!className.contains(QStringLiteral("TerminalDisplay")))
                    continue;
                terminalDisplayFound = true;
                terminalDropDisabled = !child->acceptDrops();
                terminalContextMenu = child->contextMenuPolicy() == Qt::CustomContextMenu;
            }

            if (tabs && tabs->count() >= 2) {
                auto row = [](const QString &line) { return QJsonDocument::fromJson(line.toUtf8()).object(); };
                const auto before = SessionWindow::agentTabs();
                if (before.size() == 2) {
                    const auto firstId = row(before.at(0)).value(QStringLiteral("tab_id")).toString();
                    const auto secondId = row(before.at(1)).value(QStringLiteral("tab_id")).toString();
                    tabs->tabBar()->moveTab(0, 1);
                    const auto afterMove = SessionWindow::agentTabs();
                    orderedTabSnapshot = !firstId.isEmpty() && firstId != secondId && afterMove.size() == 2 &&
                        row(afterMove.at(0)).value(QStringLiteral("tab_id")).toString() == secondId &&
                        row(afterMove.at(1)).value(QStringLiteral("tab_id")).toString() == firstId &&
                        row(afterMove.at(1)).value(QStringLiteral("tab_index")).toInt(-1) == 1;
                    SessionWindow::agentSshVisibleText(firstId);
                    const auto withActivity = SessionWindow::agentTabs();
                    activityBadgeFollowedTab = withActivity.size() == 2 &&
                        !row(withActivity.at(0)).value(QStringLiteral("agent_active")).toBool() &&
                        row(withActivity.at(1)).value(QStringLiteral("agent_active")).toBool() &&
                        !tabs->tabText(0).startsWith(QStringLiteral("[AI]")) &&
                        tabs->tabText(1).startsWith(QStringLiteral("[AI]"));
                    tabs->tabBar()->moveTab(1, 0);
                }
                window->show();
                window->activateWindow();
                tabs->setCurrentIndex(0);
                QCoreApplication::processEvents();
                auto *page = qobject_cast<SshSessionPage *>(tabs->currentWidget());
                QWidget *focused = QApplication::focusWidget();
                focusFollowedSelectedTab = page && focused &&
                    (focused == page || page->isAncestorOf(focused));

                if (cloneAction) {
                    cloneAction->trigger();
                    QCoreApplication::processEvents();
                    clonedTabCount = tabs->count();
                    cloneStartedNewSsh = waitForCounter(sshCounter, 3);
                    auto *clonedPage = qobject_cast<SshSessionPage *>(tabs->currentWidget());
                    if (waitForTerminalStop(clonedPage)) {
                        clonedPage->reconnect();
                        reconnectStartedNewSsh = waitForCounter(sshCounter, 4);
                    }
                }

                if (auto *tabBar = tabs->tabBar(); tabBar && tabs->count() >= 3) {
                    const QPoint point = tabBar->tabRect(1).center();
                    QMouseEvent middleRelease(QEvent::MouseButtonRelease, QPointF(point),
                                              QPointF(tabBar->mapToGlobal(point)),
                                              Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(tabBar, &middleRelease);
                    QCoreApplication::processEvents();
                    middleClosedTabCount = tabs->count();
                    closedTabRemoved = SessionWindow::agentTabs().size() == 2;
                }
            }
            window->close();
        }
    }

    const bool ok = sessionWindowCount == 1 && initialTabCount == 2 &&
                    clonedTabCount == 3 && middleClosedTabCount == 2 &&
                    terminalDisplayFound && terminalDropDisabled && terminalContextMenu &&
                    noPlainCtrlWindowShortcuts && closeShortcutIsShifted && findShortcutIsShifted &&
                    managerActionFound && cloneActionFound && focusFollowedSelectedTab &&
                    initialSshRuns && cloneStartedNewSsh && reconnectStartedNewSsh &&
                    orderedTabSnapshot && activityBadgeFollowedTab && closedTabRemoved;
    return ok ? 0 : 2;
}
