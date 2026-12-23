#include "dialogfixture.h"
#include "sessionactivitydialog.h"
#include <QKeyEvent>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QTabBar>

int main(int argc, char **argv)
{
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 1;
    DialogFixture::isolate(scratch);
    QApplication app(argc, argv);
    DialogFixture::setStyle(app, qEnvironmentVariableIntValue("FLPYLINK_TEST_ACTIVITY_FONT_PT"),
                           qEnvironmentVariableIntValue("FLPYLINK_TEST_ACTIVITY_DARK"));
    SessionActivityDialog dialog;
    const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_ACTIVITY_WIDTH");
    const int height = qEnvironmentVariableIntValue("FLPYLINK_TEST_ACTIVITY_HEIGHT");
    if (width > 0) dialog.resize(width, height > 0 ? height : 520);
    dialog.show();
    const auto prefix = qEnvironmentVariable("FLPYLINK_TEST_ACTIVITY_SHOT_PREFIX");
    auto capture = [&](const QString &name) {
        app.processEvents();
        return prefix.isEmpty() || dialog.grab().save(prefix + name + QStringLiteral(".png"));
    };
    auto *list = dialog.findChild<QListWidget *>(QStringLiteral("activityRows"));
    auto *filter = dialog.findChild<QLineEdit *>(QStringLiteral("activitySearch"));
    auto *sections = dialog.findChild<QTabBar *>(QStringLiteral("activitySections"));
    auto button = [&dialog](const char *name) { return dialog.findChild<QPushButton *>(QString::fromLatin1(name)); };
    auto *open = button("activityOpen");
    auto *take = button("activityTake");
    auto *give = button("activityGive");
    auto *share = button("activityShare");
    auto *revoke = button("activityRevoke");
    auto *close = button("activityClose");
    if (!list || !filter || !sections || !open || !take || !give || !share || !close || !revoke) return 2;
    using Action = SessionActivityDialog::Action;
    QList<QPair<Action, QString>> requested;
    QObject::connect(&dialog, &SessionActivityDialog::actionRequested,
                     [&requested](Action action, const QString &id) { requested.append({action, id}); });
    if (open->isEnabled() || close->isEnabled() || !capture(QStringLiteral("-empty"))) return 3;
    const auto ssh = QStringLiteral(R"({"tab_id":"tab-site","session_id":"ssh-1","title":"静态站点 · 预发布","origin":"gui","protocol":"SSH","input_owner":"shared","running":true,"selected":true,"visible":true})");
    const auto files = QStringLiteral(R"({"tab_id":"tab-files","title":"静态站点 · 资源","protocol":"SFTP","visible":true,"tab_index":1,"agent_active":true,"file_agent_allowed":true,"file_agent_local_allowed":true,"file_agent_remote_root":"/private/path"})");
    const auto ai = QStringLiteral(R"({"tab_id":"tab-backup","session_id":"ssh-2","title":"备份节点","origin":"mcp","protocol":"SSH","input_owner":"mcp","agent_active":true,"running":true,"window_index":1,"visible":false})");
    const auto closed = QStringLiteral(R"({"tab_id":"tab-build","session_id":"ssh-3","title":"构建环境","protocol":"SSH","input_owner":"shared","visible":true,"running":false,"tab_index":2})");
    const auto ftp = QStringLiteral(R"({"tab_id":"tab-view","title":"资料库","protocol":"FTP","file_agent_allowed":false,"visible":true,"tab_index":3})");
    const QStringList tasks{QStringLiteral("task-upload\t文档站\t目录同步")};
    const QStringList tabs{ssh, files, ai, closed, ftp};
    dialog.updateSnapshot(tabs, tasks);
    if (list->count() != 6 || !requested.isEmpty()) return 4;
    list->setCurrentRow(0);
    if (!capture(QStringLiteral("-ssh")) || !open->isEnabled() || !take->isEnabled() ||
        !give->isEnabled() || share->isEnabled() || revoke->isVisible()) return 5;
    take->click();
    if (requested.size() != 1 || requested.last() != qMakePair(Action::Take, QStringLiteral("ssh-1"))) return 6;
    auto user = ssh;
    user.replace(QStringLiteral("shared"), QStringLiteral("user"));
    dialog.updateSnapshot({files, user, ai, closed, ftp}, tasks);
    if (list->currentRow() != 1 || take->isEnabled() || !share->isEnabled() || !give->isEnabled()) return 7;
    share->click();
    if (requested.last() != qMakePair(Action::Share, QStringLiteral("ssh-1"))) return 8;
    sections->setCurrentIndex(1);
    if (list->count() != 3 || open->isEnabled() || close->isEnabled() || revoke->isEnabled()) return 9;
    list->setCurrentRow(0);
    const auto description = list->currentItem()->data(Qt::AccessibleTextRole).toString();
    if (!description.contains(QStringLiteral("AI 活动")) || !description.contains(QStringLiteral("传输已授权"))
        || description.contains(QStringLiteral("/private")) || !revoke->isEnabled() || take->isVisible()
        || !capture(QStringLiteral("-files"))) return 10;
    revoke->click();
    if (requested.last() != qMakePair(Action::Revoke, QStringLiteral("tab-files"))) return 11;
    sections->setCurrentIndex(3);
    if (list->count() != 1 || !revoke->isVisible()) return 12;
    // A row that disappears must not transfer its selection to another tab.
    auto other = files;
    other.replace(QStringLiteral("tab-files"), QStringLiteral("new-file-tab"));
    dialog.updateSnapshot({other, ftp, ssh}, tasks);
    if (list->count() != 1 || open->isEnabled() || revoke->isEnabled() || close->isEnabled()) return 13;
    revoke->click();
    if (requested.size() != 3) return 14;
    dialog.updateSnapshot(tabs, tasks);
    sections->setCurrentIndex(2);
    if (list->count() != 2) return 15;
    list->setCurrentRow(1);
    if (open->isEnabled() || close->isEnabled() || take->isEnabled() || revoke->isVisible()) return 16;
    sections->setCurrentIndex(0);
    filter->setText(QStringLiteral("ssh   备份"));
    if (list->count() != 1 || !capture(QStringLiteral("-filter"))) return 17;
    auto send = [filter](int key) {
        QKeyEvent press(QEvent::KeyPress, key, Qt::NoModifier);
        QApplication::sendEvent(filter, &press);
    };
    send(Qt::Key_Down);
    if (give->isEnabled() || !take->isEnabled() || !share->isEnabled()) return 18;
    send(Qt::Key_Return);
    if (requested.size() != 4 || requested.last() != qMakePair(Action::Open, QStringLiteral("tab-backup")))
        return 19;
    filter->setText(QStringLiteral("构建"));
    list->setCurrentRow(0);
    if (take->isEnabled() || give->isEnabled() || share->isEnabled() || !close->isEnabled()) return 20;
    filter->clear();
    list->setCurrentRow(4);
    if (revoke->isEnabled() || !open->isEnabled()) return 21;
    auto root = files;
    root.replace(QStringLiteral("/private/path"), QStringLiteral("/"));
    auto automatic = root;
    automatic.replace(QStringLiteral("tab-files"), QStringLiteral("tab-global"));
    automatic.replace(QStringLiteral("{"), QStringLiteral("{\"file_agent_global\":true,"));
    dialog.updateSnapshot({root, automatic, ftp}, {});
    filter->setText(QStringLiteral("远端根目录"));
    if (list->count() != 1 || list->item(0)->data(Qt::UserRole).toString() != "tab-files") return 23;
    filter->setText(QStringLiteral("全局授权 活动"));
    if (list->count() != 1 || list->item(0)->data(Qt::UserRole).toString() != "tab-global") return 24;
    list->setCurrentRow(0);
    if (!revoke->isEnabled()) return 25;
    dialog.updateSnapshot({ftp}, {});
    if (list->count() || revoke->isEnabled()) return 26;
    filter->clear();
    dialog.updateSnapshot({}, {});
    if (list->count() || close->isEnabled() || open->isEnabled() || requested.size() != 4) return 22;
    return 0;
}
