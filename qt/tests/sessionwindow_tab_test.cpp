#include "sessionwindow.h"

#include <QAction>
#include <QApplication>
#include <QKeySequence>
#include <QDir>
#include <QFile>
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
    int tabCount = -1;
    bool terminalDisplayFound = false;
    bool terminalDropDisabled = false;
    bool terminalContextMenu = false;
    bool noPlainCtrlWindowShortcuts = true;
    bool closeShortcutIsShifted = false;
    bool findShortcutIsShifted = false;
    for (QWidget *widget : QApplication::topLevelWidgets()) {
        if (auto *window = qobject_cast<SessionWindow *>(widget)) {
            ++sessionWindowCount;
            if (auto *tabs = window->findChild<QTabWidget *>())
                tabCount = tabs->count();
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
            }
            for (QWidget *child : window->findChildren<QWidget *>()) {
                const QString className = QString::fromLatin1(child->metaObject()->className());
                if (!className.contains(QStringLiteral("TerminalDisplay")))
                    continue;
                terminalDisplayFound = true;
                terminalDropDisabled = !child->acceptDrops();
                terminalContextMenu = child->contextMenuPolicy() == Qt::CustomContextMenu;
            }
            window->close();
        }
    }

    QDir(configRoot).removeRecursively();
    const bool ok = sessionWindowCount == 1 && tabCount == 2 &&
                    terminalDisplayFound && terminalDropDisabled && terminalContextMenu &&
                    noPlainCtrlWindowShortcuts && closeShortcutIsShifted && findShortcutIsShifted;
    return ok ? 0 : 2;
}
