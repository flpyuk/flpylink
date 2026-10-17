#include "sshsessionpage.h"
#include "privateagent.h"

#include <QApplication>
#include <QCheckBox>
#include <QDialog>
#include <QElapsedTimer>
#include <QFile>
#include <QLineEdit>
#include <QProcessEnvironment>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    QTemporaryDir dir;
    if (!dir.isValid()) return 2;
    const QString sshScript = dir.filePath(QStringLiteral("fake-ssh.sh"));
    QFile file(sshScript);
    if (!file.open(QIODevice::WriteOnly)) return 3;
    file.write("#!/bin/sh\n"
               "case \"$*\" in *AddKeysToAgent=yes*) echo 'PRIVATE_AGENT_OPTION_PRESENT';; esac\n"
               "if [ -S \"$SSH_AUTH_SOCK\" ]; then echo 'PRIVATE_AGENT_SOCKET_PRESENT'; fi\n"
               "if [ -z \"$SSH_ASKPASS\" ] || [ -z \"$REMMINA_QT_ASKPASS_SOCKET\" ]; then\n"
               "  echo 'BRIDGE_ENV_MISSING'\n"
               "  exit 3\n"
               "fi\n"
               "secret=$(\"$SSH_ASKPASS\" 'Enter passphrase for key test:')\n"
               "if [ \"$secret\" = 'not-a-real-secret' ]; then\n"
               "  echo 'BRIDGE_SECRET_DELIVERED'\n"
               "else\n"
               "  echo 'BRIDGE_SECRET_FAILED'\n"
               "fi\n");
    file.close();
    QFile::setPermissions(sshScript, QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner);
    qputenv("REMMINA_QT_SSH", sshScript.toUtf8());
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
    QTimer pump;
    QObject::connect(&pump, &QTimer::timeout, &app, [&] {
        for (QWidget *widget : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<QDialog *>(widget);
            if (!dialog || dialog->objectName() != QStringLiteral("remminaInWindowAskpassDialog")) continue;
            ++dialogCount;
            QLineEdit *input = dialog->findChild<QLineEdit *>(QStringLiteral("sshSecretInput"));
            QCheckBox *remember = dialog->findChild<QCheckBox *>(QStringLiteral("rememberKeyPassphrase"));
            if (!input || !remember || remember->isChecked()) { app.exit(5); return; }
            input->setText(QStringLiteral("not-a-real-secret"));
            dialog->accept();
        }
    });
    pump.start(20);
    QElapsedTimer deadline;
    deadline.start();
    while (deadline.elapsed() < 6000) {
        app.processEvents();
        if (page.visibleTerminalText().contains(QStringLiteral("BRIDGE_SECRET_DELIVERED"))) break;
        QThread::msleep(10);
    }
    const QString text = page.visibleTerminalText();
    if (!text.contains(QStringLiteral("BRIDGE_SECRET_DELIVERED"))) return 6;
    if (!text.contains(QStringLiteral("PRIVATE_AGENT_OPTION_PRESENT"))) return 10;
    if (!text.contains(QStringLiteral("PRIVATE_AGENT_SOCKET_PRESENT"))) return 11;
    if (dialogCount != 1) return 7;
    if (text.contains(QStringLiteral("not-a-real-secret"))) return 8;
    return 0;
}
