#include "privateagent.h"

#include "sshagentenvironment.h"
#include "sftpauthscope.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QStandardPaths>
#include <QThread>

#ifdef __linux__
#include <sys/prctl.h>
#include <csignal>
#include <unistd.h>
#endif

PrivateAgent::PrivateAgent()
    : m_dir(QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation))
                .filePath(QStringLiteral("remmina-qt-agent-XXXXXX")))
{
}

PrivateAgent::~PrivateAgent()
{
    if (m_started) {
        RemminaQtSshAgent::uninstallPrivateAgent();
        m_process.terminate();
        if (!m_process.waitForFinished(1200)) {
            m_process.kill();
            m_process.waitForFinished(1200);
        }
    }
    // QTemporaryDir removes the user-private agent socket directory last.
}

bool PrivateAgent::start()
{
    if (m_started) return isRunning();
    if (!m_dir.isValid()) return false;
    const QString executable = QStandardPaths::findExecutable(QStringLiteral("ssh-agent"));
    if (executable.isEmpty()) return false;

    const QString path = QDir(m_dir.path()).filePath(QStringLiteral("agent.sock"));
#ifdef __linux__
    // A crashed or force-killed GUI must not orphan its decrypted-key agent.
    m_process.setChildProcessModifier([] {
        if (::prctl(PR_SET_PDEATHSIG, SIGTERM) != 0) _exit(127);
    });
#endif
    m_process.start(executable, {QStringLiteral("-D"), QStringLiteral("-a"), path});
    if (!m_process.waitForStarted(2500)) return false;

    // ssh-agent may spawn successfully before its socket is ready.
    QElapsedTimer timer;
    timer.start();
    while (timer.elapsed() < 2000 && m_process.state() == QProcess::Running) {
        if (QFileInfo::exists(path)) {
            m_socket = QFile::encodeName(path);
#ifdef Q_OS_LINUX
            // A KIO worker for an explicit desktop-agent profile can reach
            // the original socket through this 0700 runtime directory. Don't
            // export a second socket variable to every process we start.
            const auto desktop = qgetenv("SSH_AUTH_SOCK");
            if (SftpAuthScope::isSocket(desktop))
                QFile::link(QFile::decodeName(desktop), m_dir.filePath(QStringLiteral("desktop.sock")));
#endif
            RemminaQtSshAgent::installPrivateAgent(m_socket);
            m_started = true;
            return true;
        }
        QThread::msleep(15);
    }
    m_process.kill();
    m_process.waitForFinished(1000);
    return false;
}

bool PrivateAgent::isRunning() const
{
    return m_started && m_process.state() == QProcess::Running;
}

QByteArray PrivateAgent::socket() const
{
    return isRunning() ? m_socket : QByteArray{};
}
