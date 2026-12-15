#include "sshsessionpage.h"
#include "privateagent.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPushButton>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <cstdio>

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    QTemporaryDir dir;
    if (!dir.isValid()) return 2;
    const QString sshScript = dir.filePath(QStringLiteral("fake-ssh.sh"));
    const QString statusPath = dir.filePath(QStringLiteral("ssh-status.txt"));
    QFile file(sshScript);
    if (!file.open(QIODevice::WriteOnly)) return 3;
    // Do not inspect QTermWidget's visible screen after this short-lived
    // subprocess exits: Arch and Debian QTermWidget versions may clear the
    // screen at different moments. Record only non-sensitive test milestones.
    file.write("#!/bin/sh\n"
               "case \"$*\" in *AddKeysToAgent=yes*) echo 'PRIVATE_AGENT_OPTION_PRESENT' >> \"$REMMINA_QT_TEST_STATUS\";; esac\n"
               "if [ -S \"$SSH_AUTH_SOCK\" ]; then echo 'PRIVATE_AGENT_SOCKET_PRESENT' >> \"$REMMINA_QT_TEST_STATUS\"; fi\n"
               "if [ -z \"$SSH_ASKPASS\" ] || [ -z \"$REMMINA_QT_ASKPASS_SOCKET\" ]; then\n"
               "  echo 'BRIDGE_ENV_MISSING' >> \"$REMMINA_QT_TEST_STATUS\"\n"
               "  exit 3\n"
               "fi\n"
               "if \"$SSH_ASKPASS\" 'The authenticity of host test.invalid cannot be established.\n"
               "ED25519 key fingerprint is SHA256:SYNTHETIC-DEMO-NOT-A-REAL-KEY.\n"
               "Are you sure you want to continue connecting (yes/no)?' >/dev/null; then\n"
               "  echo 'UNEXPECTED_HOST_ACCEPTANCE' >> \"$REMMINA_QT_TEST_STATUS\"\n"
               "  exit 4\n"
               "fi\n"
               "echo 'ABOUT_TO_ASKPASS' >> \"$REMMINA_QT_TEST_STATUS\"\n"
               "secret=$(\"$SSH_ASKPASS\" 'Enter passphrase for key test:')\n"
               "if [ \"$secret\" = 'not-a-real-secret' ]; then\n"
               "  echo 'BRIDGE_SECRET_DELIVERED' >> \"$REMMINA_QT_TEST_STATUS\"\n"
               "else\n"
               "  echo 'BRIDGE_SECRET_FAILED' >> \"$REMMINA_QT_TEST_STATUS\"\n"
               "fi\n");
    file.close();
    QFile::setPermissions(sshScript, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    qputenv("REMMINA_QT_SSH", sshScript.toUtf8());
    qputenv("REMMINA_QT_TEST_STATUS", QFile::encodeName(statusPath));
    QApplication app(argc, argv);
    RemminaProfile profile;
    profile.name = QStringLiteral("Local Askpass GUI Test");
    profile.protocol = QStringLiteral("SSH");
    profile.server = QStringLiteral("example.invalid");
    profile.sshAuth = 1;
    profile.sshPrivateKey = dir.filePath(QStringLiteral("dummy-private-key"));
    profile.filePath = dir.filePath(QStringLiteral("fake-profile.remmina"));
    PrivateAgent privateAgent;
    if (!privateAgent.start()) return 9;
    SshSessionPage page(profile);
    page.show();
    int dialogCount = 0;
    bool hostPromptSafe = false;
    QTimer pump;
    QObject::connect(&pump, &QTimer::timeout, &app, [&] {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<QDialog *>(widget);
            if (!dialog || dialog->objectName() != QStringLiteral("remminaInWindowAskpassDialog")) continue;
            ++dialogCount;
            QLineEdit *input = dialog->findChild<QLineEdit *>(QStringLiteral("sshSecretInput"));
            QCheckBox *remember = dialog->findChild<QCheckBox *>(QStringLiteral("rememberKeyPassphrase"));
            auto *buttons = dialog->findChild<QDialogButtonBox *>();
            if (buttons && buttons->button(QDialogButtonBox::No)) {
                auto *prompt = dialog->findChild<QLabel *>(QStringLiteral("sshPrompt"));
                auto *reject = buttons->button(QDialogButtonBox::No);
                hostPromptSafe = !input && !remember && reject->isDefault()
                    && reject == dialog->focusWidget() && prompt
                    && prompt->textFormat() == Qt::PlainText
                    && prompt->textInteractionFlags().testFlag(Qt::TextSelectableByMouse);
                const auto shot = qEnvironmentVariable("FLPYLINK_TEST_HOST_PROMPT_SHOT");
                if (!shot.isEmpty() && !dialog->grab().save(shot)) hostPromptSafe = false;
                reject->click();
                return;
            }
            if (!input || !remember || remember->isChecked()) { dialog->reject(); return; }
            input->setText(QStringLiteral("not-a-real-secret"));
            dialog->accept();
        }
    });
    pump.start(20);
    QElapsedTimer deadline;
    deadline.start();
    QByteArray milestones;
    while (deadline.elapsed() < 8000) {
        app.processEvents();
        QFile status(statusPath);
        if (status.open(QIODevice::ReadOnly)) milestones = status.readAll();
        if (milestones.contains("BRIDGE_SECRET_DELIVERED")) break;
        QThread::msleep(10);
    }
    // Emit names of milestones only, never input values, upon failure.
    auto check = [&](bool ok, int code, const char *condition) {
        if (!ok)
            std::fprintf(stderr, "askpass GUI regression failed: %s; dialog_count=%d; "
                                 "ssh_started=%d, askpass_started=%d, bridge_delivered=%d\n",
                         condition, dialogCount,
                         int(milestones.contains("PRIVATE_AGENT_OPTION_PRESENT")),
                         int(milestones.contains("ABOUT_TO_ASKPASS")),
                         int(milestones.contains("BRIDGE_SECRET_DELIVERED")));
        return ok ? 0 : code;
    };
    if (const int code = check(milestones.contains("BRIDGE_SECRET_DELIVERED"), 6, "bridge delivery")) return code;
    if (const int code = check(milestones.contains("PRIVATE_AGENT_OPTION_PRESENT"), 10, "SSH arguments")) return code;
    if (const int code = check(milestones.contains("PRIVATE_AGENT_SOCKET_PRESENT"), 11, "agent socket")) return code;
    if (const int code = check(dialogCount == 2 && hostPromptSafe && !milestones.contains("UNEXPECTED_HOST_ACCEPTANCE"), 7, "host prompt defaults to reject, then separate passphrase dialog")) return code;
    if (const int code = check(!milestones.contains("not-a-real-secret"), 8, "no plaintext in status")) return code;
    return 0;
}
