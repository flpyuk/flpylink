#pragma once

#include <QByteArray>
#include <QtGlobal>

namespace RemminaQtSshAgent {
inline int g_passwordSftpSuppressionCount = 0;
inline QByteArray g_originalSocket;
inline bool g_originalSocketCaptured = false;

inline void acquirePasswordSftpSuppression()
{
    if (g_passwordSftpSuppressionCount++ != 0)
        return;
    g_originalSocket = qgetenv("SSH_AUTH_SOCK");
    g_originalSocketCaptured = true;
    qunsetenv("SSH_AUTH_SOCK");
}

inline void releasePasswordSftpSuppression()
{
    if (g_passwordSftpSuppressionCount <= 0)
        return;
    if (--g_passwordSftpSuppressionCount != 0)
        return;
    if (g_originalSocketCaptured && !g_originalSocket.isEmpty())
        qputenv("SSH_AUTH_SOCK", g_originalSocket);
    else
        qunsetenv("SSH_AUTH_SOCK");
}

inline QByteArray socketForSshChild()
{
    if (g_passwordSftpSuppressionCount > 0 && g_originalSocketCaptured)
        return g_originalSocket;
    return qgetenv("SSH_AUTH_SOCK");
}
}
