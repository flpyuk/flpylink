#include "sshagentenvironment.h"

#include <QByteArray>
#include <QtGlobal>

int main()
{
    const QByteArray original = qgetenv("SSH_AUTH_SOCK");
    qputenv("SSH_AUTH_SOCK", QByteArrayLiteral("/run/user/1000/test-gcr-agent"));

    RemminaQtSshAgent::acquirePasswordSftpSuppression();
    if (qEnvironmentVariableIsSet("SSH_AUTH_SOCK")) return 1;
    if (RemminaQtSshAgent::socketForSshChild() != QByteArrayLiteral("/run/user/1000/test-gcr-agent")) return 2;

    RemminaQtSshAgent::acquirePasswordSftpSuppression();
    RemminaQtSshAgent::releasePasswordSftpSuppression();
    if (qEnvironmentVariableIsSet("SSH_AUTH_SOCK")) return 3;

    RemminaQtSshAgent::releasePasswordSftpSuppression();
    if (qgetenv("SSH_AUTH_SOCK") != QByteArrayLiteral("/run/user/1000/test-gcr-agent")) return 4;

    if (original.isEmpty()) qunsetenv("SSH_AUTH_SOCK");
    else qputenv("SSH_AUTH_SOCK", original);
    return 0;
}
