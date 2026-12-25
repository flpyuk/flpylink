#include "connectionapprovaldialog.h"
#include "dialogfixture.h"
#include "profiletypes.h"

#include <QKeyEvent>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>

int main(int argc, char **argv)
{
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 1;
    DialogFixture::isolate(scratch);
    QApplication app(argc, argv);
    DialogFixture::setStyle(app, 11, qEnvironmentVariableIntValue("FLPYLINK_TEST_APPROVAL_DARK"));
    const auto prefix = qEnvironmentVariable("FLPYLINK_TEST_APPROVAL_SHOT_PREFIX");
    RemminaProfile profile;
    profile.name = QStringLiteral("客户网站 · 生产环境");
    profile.protocol = QStringLiteral("SFTP");
    profile.server = QStringLiteral("files.example.invalid:22");
    profile.group = QStringLiteral("项目 / 华东");
    profile.labels = QStringLiteral("网站,生产,运维");
    profile.filePath = QStringLiteral("/home/example/.local/share/remmina/production-site.remmina");
    profile.username = QStringLiteral("PRIVATE_USER");
    profile.sshPrivateKey = QStringLiteral("PRIVATE_KEY");
    for (const auto &mode : {"file", "ssh", "desktop", "long"}) {
        const auto sample = QString::fromLatin1(mode);
        const bool narrow = sample == QStringLiteral("long");
        if (sample == "ssh") profile.protocol = QStringLiteral("SSH");
        if (sample == "desktop") profile.protocol = QStringLiteral("RDP");
        if (narrow) {
            profile.protocol = QStringLiteral("FTP");
            profile.labels = QString(140, 'x');
            profile.filePath = QStringLiteral("/home/example/") + QString(192, 'a') + ".remmina";
            profile.name = QStringLiteral("<b>plain text</b>");
            profile.group.clear();
        }
        ConnectionApprovalDialog dialog(profile, !narrow);
        if (narrow) dialog.resize(340, 350);
        dialog.show();
        app.processEvents();
        auto *accept = dialog.findChild<QPushButton *>("approveConnection");
        auto *deny = dialog.findChild<QPushButton *>("rejectConnection");
        auto *area = dialog.findChild<QScrollArea *>();
        if (!dialog.windowTitle().contains("AI") || !accept || !deny || !area || !deny->isDefault()
            || accept->autoDefault() || accept->isDefault() || !deny->hasFocus()) return 2;
        if (area->horizontalScrollBar()->maximum() > 0) return 3;
        QStringList shown;
        for (auto *label : dialog.findChildren<QLabel *>()) {
            if (label->text().isEmpty()) continue;
            shown << label->text();
            if (area->isAncestorOf(label) && label->textFormat() != Qt::PlainText) return 4;
        }
        for (const auto &field : {profile.protocol, profile.server, profile.name, profile.filePath,
                                  profile.group.isEmpty() ? QStringLiteral("未设置") : profile.group, profile.labels})
            if (!shown.contains(field)) return 5;
        const auto all = shown.join('\n');
        if (all.contains(profile.username) || all.contains(profile.sshPrivateKey)) return 6;
        if ((sample == "file" && !all.contains("全局文件授权已开启")) ||
            (sample == "ssh" && !all.contains("共享终端")) ||
            (sample == "desktop" && !all.contains("远程桌面由你操作")) ||
            (narrow && !all.contains("全局文件授权已关闭"))) return 7;
        if (!prefix.isEmpty() && !dialog.grab().save(prefix + "-" + sample + ".png")) return 8;
        if (narrow) {
            if (area->verticalScrollBar()->maximum() <= 0) return 11;
            area->verticalScrollBar()->setValue(area->verticalScrollBar()->maximum());
            if (!prefix.isEmpty() && !dialog.grab().save(prefix + "-path.png")) return 12;
        }
        if (sample == "desktop") {
            accept->click();
            if (dialog.isVisible() || dialog.result() != QDialog::Accepted) return 9;
        } else {
            if (narrow) accept->setFocus();
            QKeyEvent key(QEvent::KeyPress, sample == "ssh" ? Qt::Key_Escape : Qt::Key_Return,
                          Qt::NoModifier);
            QApplication::sendEvent(dialog.focusWidget(), &key);
            if (dialog.isVisible() || dialog.result() != QDialog::Rejected) return 10;
        }
    }
}
