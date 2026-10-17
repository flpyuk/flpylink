#pragma once

#include <QByteArray>
#include <QProcess>
#include <QTemporaryDir>

// Keeps a *separate* ssh-agent alive for this GUI process only. KIO workers
// spawned from this process inherit SSH_AUTH_SOCK and can reuse the private key
// unlocked by the native OpenSSH terminal. No system ssh config is modified.
class PrivateAgent {
public:
    PrivateAgent();
    ~PrivateAgent();
    PrivateAgent(const PrivateAgent &) = delete;
    PrivateAgent &operator=(const PrivateAgent &) = delete;

    bool start();
    bool isRunning() const;
    QByteArray socket() const;

private:
    QTemporaryDir m_dir;
    QProcess m_process;
    QByteArray m_socket;
    bool m_started = false;
};
