#pragma once

#include <QByteArray>
#include <QSet>
#include <QtGlobal>

namespace RemminaQtSshAgent {
inline QByteArray g_privateSocket;
inline QSet<QByteArray> g_sftpLoadedKeys;
inline QByteArray g_priorExternalSocket;
inline bool g_externalSocketCaptured = false;

inline void installPrivateAgent(const QByteArray &socket)
{
    if (socket.isEmpty() || !g_privateSocket.isEmpty()) return;
    g_priorExternalSocket = qgetenv("SSH_AUTH_SOCK");
    g_externalSocketCaptured = true;
    g_privateSocket = socket;
    qputenv("SSH_AUTH_SOCK", socket);
}

inline void uninstallPrivateAgent()
{
    if (g_privateSocket.isEmpty()) return;
    if (g_externalSocketCaptured && !g_priorExternalSocket.isEmpty())
        qputenv("SSH_AUTH_SOCK", g_priorExternalSocket);
    else
        qunsetenv("SSH_AUTH_SOCK");
    g_privateSocket.clear();
    g_sftpLoadedKeys.clear();
    g_priorExternalSocket.clear();
    g_externalSocketCaptured = false;
}

inline bool hasPrivateAgent() { return !g_privateSocket.isEmpty(); }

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

inline QByteArray socketForSshChild(int sshAuth = -1)
{
    // Explicit SSH-Agent auth must keep using the user's ORIGINAL agent.
    // Never silently move those keys into our application-scoped agent.
    if (sshAuth == 2 && g_externalSocketCaptured)
        return g_priorExternalSocket;
    if (sshAuth == 1 && !g_privateSocket.isEmpty())
        return g_privateSocket;
    if (g_passwordSftpSuppressionCount > 0 && g_originalSocketCaptured)
        return g_originalSocket;
    return qgetenv("SSH_AUTH_SOCK");
}
}
