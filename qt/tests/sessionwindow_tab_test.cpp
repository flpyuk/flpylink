#include "sessionwindow.h"
#include "sshsessionpage.h"

#include <QAction>
#include <QApplication>
#include <QKeySequence>
#include <QDir>
#include <QFile>
#include <QMouseEvent>
#include <QPointer>
#include <QTabBar>
#include <QTabWidget>
#include <QTextStream>

int main(int argc, char **argv)
{
    const QString configRoot = QDir::temp().filePath(
        QStringLiteral("remmina-qt-session-tabs-%1").arg(QCoreApplication::applicationPid()));
    QDir().mkpath(configRoot + QStringLiteral("/remmina"));
    qputenv("XDG_CONFIG_HOME", configRoot.toUtf8());
    qputenv("REMMINA_QT_SSH", QByteArrayLiteral("/bin/true"));

    QFile pref(configRoot + QStringLiteral("/remmina/remmina.pref"));
    if (!pref.open(QIODevice::WriteOnly | QIODevice::Text))
        return 1;
    QTextStream(&pref) << "[remmina_pref]\ntab_mode=0\n";
    pref.close();

    QApplication app(argc, argv);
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
                }

                if (auto *tabBar = tabs->tabBar(); tabBar && tabs->count() >= 3) {
                    const QPoint point = tabBar->tabRect(1).center();
                    QMouseEvent middleRelease(QEvent::MouseButtonRelease, QPointF(point),
                                              QPointF(tabBar->mapToGlobal(point)),
                                              Qt::MiddleButton, Qt::NoButton, Qt::NoModifier);
                    QApplication::sendEvent(tabBar, &middleRelease);
                    QCoreApplication::processEvents();
                    middleClosedTabCount = tabs->count();
                }
            }
            window->close();
        }
    }

    QDir(configRoot).removeRecursively();
    const bool ok = sessionWindowCount == 1 && initialTabCount == 2 &&
                    clonedTabCount == 3 && middleClosedTabCount == 2 &&
                    terminalDisplayFound && terminalDropDisabled && terminalContextMenu &&
                    noPlainCtrlWindowShortcuts && closeShortcutIsShifted && findShortcutIsShifted &&
                    managerActionFound && cloneActionFound && focusFollowedSelectedTab;
    return ok ? 0 : 2;
}
