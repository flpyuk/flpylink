#include "mcpoperations.h"

#include "profileconnection.h"
#include "protocolhelpers.h"

#include <QDBusConnection>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QProcessEnvironment>
#include <QSocketNotifier>
#include <QStandardPaths>
#include <QUuid>

#include <cerrno>
#include <csignal>
#include <cstring>
#include <fcntl.h>
#if defined(Q_OS_MACOS)
#include <util.h>
#else
#include <pty.h>
#endif
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>
#include <vector>

namespace {
constexpr int defaultTimeout = 30000;
constexpr int maxTimeout = 120000;
constexpr qsizetype maxOutput = 256 * 1024;
constexpr qsizetype maxPtyBuffer = 128 * 1024;
constexpr int maxSessions = 8;

QJsonObject answer(const QString &message, bool failed = false)
{
    return {{QStringLiteral("content"), QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                                                  {QStringLiteral("text"), message}}}},
            {QStringLiteral("isError"), failed}};
}

QJsonObject answerData(const QJsonObject &data, bool failed = false)
{
    return answer(QString::fromUtf8(QJsonDocument(data).toJson(QJsonDocument::Compact)), failed);
}

QString commandExecutable(const char *environment, const QString &fallback)
{
    const QString explicitPath = qEnvironmentVariable(environment).trimmed();
    return explicitPath.isEmpty() ? QStandardPaths::findExecutable(fallback) : explicitPath;
}

bool loadProfile(const QJsonObject &args, RemminaProfile *profile, QString *error)
{
    const QString selector = args.value(QStringLiteral("profile")).toString().trimmed();
    if (selector.isEmpty()) { *error = QStringLiteral("profile is required"); return false; }
    if (!findRemminaProfile(selector, profile, error)) return false;
    if (!profileSupportsSsh(*profile)) {
        *error = QStringLiteral("profile is not an SSH/SFTP profile");
        return false;
    }
    return true;
}

QJsonObject credentialError(const QString &code, const QString &detail)
{
    const auto message = QStringLiteral("saved password unavailable. ") + detail +
        QStringLiteral(" Try session_open with the saved profile. If awaiting_confirmation, ask the user to "
                       "confirm in FlpyLink and poll session_open_status with request_id. "
                       "Check file grants with tab_list. Never send credentials through MCP.");
    auto result = answer(message, true);
    result.insert(QStringLiteral("structuredContent"),
                  QJsonObject{{QStringLiteral("ok"), false}, {QStringLiteral("reason_code"), code},
                              {QStringLiteral("error"), message}});
    return result;
}

QJsonObject configureAuthentication(const RemminaProfile &profile, QProcessEnvironment *env)
{
    // Independent OpenSSH jobs cannot use a file tab's permission or KIO login.
    const bool password = profile.sshAuth == 0 || profile.sshAuth == 5;
    if (password) {
        const QFileInfo helper(askpassHelperPath());
        if (!helper.isFile() || !helper.isExecutable())
            return credentialError(QStringLiteral("credential_helper_unavailable"),
                                   QStringLiteral("Reinstall FlpyLink with its matching executable askpass helper."));
        if (!profileSecretStored(profile, QByteArrayLiteral("password"))) {
#ifdef Q_OS_LINUX
            if (!QDBusConnection::sessionBus().isConnected())
                return credentialError(QStringLiteral("desktop_bus_unavailable"),
                                       QStringLiteral("Reconnect MCP in FlpyLink's desktop session to reach the wallet over D-Bus."));
#endif
            return credentialError(QStringLiteral("credential_unavailable"),
                                   QStringLiteral("Check wallet access and the saved password in FlpyLink."));
        }
    }
    *env = sshEnvironmentForProfile(profile);
    // Authentication failures must not become an interactive prompt in MCP.
    env->insert(QStringLiteral("SSH_ASKPASS_REQUIRE"), QStringLiteral("force"));
    env->insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
    env->remove(QStringLiteral("REMMINA_SECRET_KEY"));
    return {};
}

QString fsCommand(const QString &action, const QJsonObject &args)
{
    auto quoted = [&](const QString &field) { return shellQuote(args.value(field).toString()); };
    if (action == QStringLiteral("ls"))
        return QStringLiteral("ls -la -- ") + shellQuote(
            args.value(QStringLiteral("path")).toString().isEmpty()
                ? QStringLiteral(".") : args.value(QStringLiteral("path")).toString());
    if (action == QStringLiteral("stat"))
        return QStringLiteral("stat -- ") + quoted(QStringLiteral("path"));
    if (action == QStringLiteral("cat"))
        return QStringLiteral("cat -- ") + quoted(QStringLiteral("path"));
    if (action == QStringLiteral("mkdir"))
        return QStringLiteral("mkdir -p -- ") + quoted(QStringLiteral("path"));
    if (action == QStringLiteral("rm"))
        return QStringLiteral("rm -- ") + quoted(QStringLiteral("path"));
    if (action == QStringLiteral("cp"))
        return QStringLiteral("cp -a -- ") + quoted(QStringLiteral("source")) + QLatin1Char(' ') + quoted(QStringLiteral("destination"));
    if (action == QStringLiteral("mv"))
        return QStringLiteral("mv -- ") + quoted(QStringLiteral("source")) + QLatin1Char(' ') + quoted(QStringLiteral("destination"));
    return {};
}

QJsonObject runProcess(const QString &program, const QStringList &arguments,
                       const QProcessEnvironment &environment, int timeout)
{
    if (program.isEmpty()) return answer(QStringLiteral("required OpenSSH executable not found"), true);
    QProcess process;
    process.setProcessEnvironment(environment);
    process.setProcessChannelMode(QProcess::MergedChannels);
    // Closing stdin prevents remote commands from hanging waiting for agent input.
    process.setInputChannelMode(QProcess::ManagedInputChannel);
    process.start(program, arguments);
    if (!process.waitForStarted(3000)) return answer(QStringLiteral("unable to start OpenSSH process"), true);
    process.closeWriteChannel();
    QByteArray output;
    bool truncated = false;
    bool timedOut = false;
    QElapsedTimer timer;
    timer.start();
    while (process.state() != QProcess::NotRunning && timer.elapsed() < timeout) {
        process.waitForReadyRead(qMax(1, qMin(100, timeout - int(timer.elapsed()))));
        QByteArray part = process.readAllStandardOutput();
        if (output.size() + part.size() > maxOutput) {
            output.append(part.left(maxOutput - output.size()));
            truncated = true;
            process.kill();
            break;
        }
        output.append(part);
    }
    if (process.state() != QProcess::NotRunning) {
        timedOut = !truncated;
        process.kill();
        process.waitForFinished(2000);
    }
    QByteArray last = process.readAllStandardOutput();
    if (last.size() + output.size() > maxOutput) truncated = true;
    else output.append(last);
    const int code = process.exitStatus() == QProcess::NormalExit ? process.exitCode() : -1;
    return answerData({{QStringLiteral("exit_code"), code},
                       {QStringLiteral("output"), QString::fromUtf8(output)},
                       {QStringLiteral("timed_out"), timedOut},
                       {QStringLiteral("truncated"), truncated}},
                      timedOut || truncated || code != 0);
}

int timeoutFor(const QJsonObject &args)
{
    const int provided = args.value(QStringLiteral("timeout_ms")).toInt(defaultTimeout);
    return qBound(1000, provided, maxTimeout);
}
}

McpOperations::McpOperations(QObject *parent) : QObject(parent) {}

McpOperations::~McpOperations()
{
    for (PtySession *session : std::as_const(ptys)) destroyPty(session);
    ptys.clear();
}

bool McpOperations::supports(const QString &name)
{
    static const QStringList all = {
        QStringLiteral("ssh_exec"), QStringLiteral("ssh_pty_start"),
        QStringLiteral("ssh_pty_read"), QStringLiteral("ssh_pty_write"),
        QStringLiteral("ssh_pty_close"), QStringLiteral("sftp_ls"),
        QStringLiteral("sftp_stat"), QStringLiteral("sftp_cat"),
        QStringLiteral("sftp_mkdir"), QStringLiteral("sftp_rm"),
        QStringLiteral("sftp_cp"), QStringLiteral("sftp_mv"),
        QStringLiteral("sftp_get"), QStringLiteral("sftp_put")
    };
    return all.contains(name);
}

QJsonObject McpOperations::call(const QString &name, const QJsonObject &args)
{
    if (name == QStringLiteral("ssh_pty_start")) return startPty(args);
    if (name == QStringLiteral("ssh_pty_read")) return readPty(args);
    if (name == QStringLiteral("ssh_pty_write")) return writePty(args);
    if (name == QStringLiteral("ssh_pty_close")) return closePty(args);
    return execute(name, args);
}

QJsonObject McpOperations::execute(const QString &name, const QJsonObject &args)
{
    RemminaProfile profile;
    QString error;
    if (!loadProfile(args, &profile, &error)) return answer(error, true);
    QProcessEnvironment environment;
    const auto failure = configureAuthentication(profile, &environment);
    if (!failure.isEmpty()) return failure;

    QStringList arguments;
    QString program;
    if (name == QStringLiteral("sftp_get") || name == QStringLiteral("sftp_put")) {
        const QString source = args.value(QStringLiteral("source")).toString();
        const QString destination = args.value(QStringLiteral("destination")).toString();
        if (source.isEmpty() || destination.isEmpty())
            return answer(QStringLiteral("source and destination are required"), true);
        const QString remote = scpRemoteTarget(profile,
            name == QStringLiteral("sftp_get") ? source : destination, &error);
        if (!error.isEmpty()) return answer(error, true);
        arguments = scpArgumentsForProfile(profile, &error);
        if (!error.isEmpty()) return answer(error, true);
        if (name == QStringLiteral("sftp_get")) arguments << remote << destination;
        else arguments << source << remote;
        program = commandExecutable("REMMINA_QT_SCP", QStringLiteral("scp"));
    } else {
        QString command;
        if (name == QStringLiteral("ssh_exec")) {
            command = args.value(QStringLiteral("command")).toString();
            if (command.trimmed().isEmpty()) return answer(QStringLiteral("command is required"), true);
        } else {
            const QString action = name.mid(5);
            if (action == QStringLiteral("cp") || action == QStringLiteral("mv")) {
                if (args.value(QStringLiteral("source")).toString().isEmpty() ||
                    args.value(QStringLiteral("destination")).toString().isEmpty())
                    return answer(QStringLiteral("source and destination are required"), true);
            } else if (args.value(QStringLiteral("path")).toString().isEmpty() &&
                       action != QStringLiteral("ls")) {
                return answer(QStringLiteral("path is required"), true);
            }
            command = fsCommand(action, args);
            if (command.isEmpty()) return answer(QStringLiteral("unknown SFTP operation"), true);
        }
        arguments = sshArgumentsForProfile(profile, false, &error);
        if (!error.isEmpty()) return answer(error, true);
        arguments << command;
        program = commandExecutable("REMMINA_QT_SSH", QStringLiteral("ssh"));
    }
    return runProcess(program, arguments, environment, timeoutFor(args));
}

void McpOperations::drainPty(PtySession *session)
{
    if (session->master < 0) return;
    char data[8192];
    while (true) {
        const ssize_t n = ::read(session->master, data, sizeof(data));
        if (n > 0) {
            session->pending.append(data, n);
            if (session->pending.size() > maxPtyBuffer) {
                session->pending.remove(0, session->pending.size() - maxPtyBuffer);
                session->lostOutput = true;
            }
        } else {
            if (n == 0 || (errno != EINTR && errno != EAGAIN)) {
                session->reader->setEnabled(false);
            }
            if (n < 0 && errno == EINTR) continue;
            break;
        }
    }
}

void McpOperations::updatePty(PtySession *session)
{
    if (session->ended) return;
    int status = 0;
    const pid_t result = ::waitpid(pid_t(session->pid), &status, WNOHANG);
    if (result == pid_t(session->pid) || (result < 0 && errno == ECHILD)) {
        session->ended = true;
        session->exitCode = WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        drainPty(session);
        if (session->reader) session->reader->setEnabled(false);
    }
}

void McpOperations::destroyPty(PtySession *session)
{
    if (session->reader) { delete session->reader; session->reader = nullptr; }
    if (session->master >= 0) { ::close(session->master); session->master = -1; }
    if (!session->ended && session->pid > 0) {
        ::kill(-pid_t(session->pid), SIGTERM);
        ::kill(pid_t(session->pid), SIGTERM);
        // Do not leave orphan SSH clients if the MCP session closes.
        if (::waitpid(pid_t(session->pid), nullptr, WNOHANG) == 0) {
            ::kill(-pid_t(session->pid), SIGKILL);
            ::kill(pid_t(session->pid), SIGKILL);
            ::waitpid(pid_t(session->pid), nullptr, 0);
        }
    }
    delete session;
}

QJsonObject McpOperations::startPty(const QJsonObject &args)
{
    if (ptys.size() >= maxSessions) return answer(QStringLiteral("maximum 8 standalone PTYs per MCP client"), true);
    RemminaProfile profile;
    QString error;
    if (!loadProfile(args, &profile, &error)) return answer(error, true);
    QProcessEnvironment environment;
    const auto failure = configureAuthentication(profile, &environment);
    if (!failure.isEmpty()) return failure;
    QStringList argsList = sshArgumentsForProfile(profile, true, &error);
    if (!error.isEmpty()) return answer(error, true);
    const QString executable = commandExecutable("REMMINA_QT_SSH", QStringLiteral("ssh"));
    if (executable.isEmpty()) return answer(QStringLiteral("SSH executable not found"), true);
    // Build argv/envp before fork to avoid Qt allocations in the child.
    std::vector<QByteArray> values;
    values.emplace_back(QFile::encodeName(executable));
    for (const QString &arg : argsList) values.emplace_back(arg.toLocal8Bit());
    std::vector<char *> argv;
    for (QByteArray &value : values) argv.push_back(value.data());
    argv.push_back(nullptr);
    std::vector<QByteArray> variables;
    for (const QString &entry : environment.toStringList()) variables.emplace_back(entry.toLocal8Bit());
    std::vector<char *> envp;
    for (QByteArray &variable : variables) envp.push_back(variable.data());
    envp.push_back(nullptr);
    int master = -1;
    const pid_t pid = ::forkpty(&master, nullptr, nullptr, nullptr);
    if (pid < 0) return answer(QStringLiteral("cannot allocate SSH PTY"), true);
    if (pid == 0) {
        ::execve(values.front().constData(), argv.data(), envp.data());
        _exit(127);
    }
    const int flags = ::fcntl(master, F_GETFL, 0);
    ::fcntl(master, F_SETFL, flags | O_NONBLOCK);
    auto *session = new PtySession;
    session->profile = profile.name;
    session->master = master;
    session->pid = pid;
    session->reader = new QSocketNotifier(master, QSocketNotifier::Read, this);
    connect(session->reader, &QSocketNotifier::activated, this, [this, session] { drainPty(session); updatePty(session); });
    const QString id = QStringLiteral("pty-") + QUuid::createUuid().toString(QUuid::Id128).left(16);
    ptys.insert(id, session);
    return answerData({{QStringLiteral("session_id"), id},
                       {QStringLiteral("state"), QStringLiteral("running")},
                       {QStringLiteral("hint"), QStringLiteral("ssh_pty_read reads output, ssh_pty_write sends literal text; include \\n to execute")}});
}

QJsonObject McpOperations::readPty(const QJsonObject &args)
{
    const QString id = args.value(QStringLiteral("session_id")).toString();
    PtySession *session = ptys.value(id, nullptr);
    if (!session) return answer(QStringLiteral("PTY not found; start a new session"), true);
    drainPty(session);
    updatePty(session);
    const QString output = QString::fromUtf8(session->pending);
    const bool lost = session->lostOutput;
    session->pending.clear();
    session->lostOutput = false;
    return answerData({{QStringLiteral("state"), session->ended ? QStringLiteral("ended") : QStringLiteral("running")},
                       {QStringLiteral("exit_code"), session->ended ? session->exitCode : -1},
                       {QStringLiteral("output"), output},
                       {QStringLiteral("output_lost"), lost}});
}

QJsonObject McpOperations::writePty(const QJsonObject &args)
{
    const QString id = args.value(QStringLiteral("session_id")).toString();
    PtySession *session = ptys.value(id, nullptr);
    if (!session) return answer(QStringLiteral("PTY not found"), true);
    updatePty(session);
    if (session->ended) return answer(QStringLiteral("PTY has ended"), true);
    const QByteArray bytes = args.value(QStringLiteral("text")).toString().toUtf8();
    if (bytes.isEmpty() || bytes.size() > 8192)
        return answer(QStringLiteral("text must be 1..8192 UTF-8 bytes"), true);
    const ssize_t written = ::write(session->master, bytes.constData(), bytes.size());
    if (written < 0 || written != bytes.size())
        return answer(QStringLiteral("PTY write failed or would block; retry"), true);
    return answerData({{QStringLiteral("bytes_written"), int(written)}});
}

QJsonObject McpOperations::closePty(const QJsonObject &args)
{
    PtySession *session = ptys.take(args.value(QStringLiteral("session_id")).toString());
    if (!session) return answer(QStringLiteral("PTY not found"), true);
    destroyPty(session);
    return answer(QStringLiteral("PTY closed"));
}

QJsonObject McpOperations::listPtys()
{
    QJsonArray sessions;
    for (auto it = ptys.cbegin(); it != ptys.cend(); ++it) {
        auto *session = it.value();
        updatePty(session);
        sessions.append(QJsonObject{{QStringLiteral("id"), it.key()},
            {QStringLiteral("profile"), session->profile}, {QStringLiteral("title"), session->profile},
            {QStringLiteral("state"), session->ended ? QStringLiteral("ended") : QStringLiteral("background")},
            {QStringLiteral("source"), QStringLiteral("mcp-headless")},
            {QStringLiteral("input_owner"), QStringLiteral("mcp")},
            {QStringLiteral("visibility"), QStringLiteral("headless")}});
    }
    return answer(QString::fromUtf8(QJsonDocument(sessions).toJson(QJsonDocument::Compact)));
}
