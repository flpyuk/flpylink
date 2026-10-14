#include "profileconnection.h"
#include "protocolhelpers.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QDBusReply>
#include <QFile>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTextStream>

#include <cerrno>
#include <cstdio>
#include <cstring>
#include <vector>

#ifdef Q_OS_UNIX
#include <unistd.h>
#endif

namespace {
QTextStream qout(stdout);
QTextStream qerr(stderr);

void printUsage()
{
    qout << "Usage:\n"
         << "  remmina-qtctl profile list\n"
         << "  remmina-qtctl profile show <profile> [--details]\n";
    qout << "  remmina-qtctl exec <profile> -- <command>\n"
         << "  remmina-qtctl shell <profile>\n"
         << "  remmina-qtctl pty <profile>            # new standalone SSH PTY\n"
         << "  remmina-qtctl session list\n"
         << "  remmina-qtctl session view <session>\n"
         << "  remmina-qtctl session send <session> -- <literal-text>\n"
         << "  remmina-qtctl session key <session> <key>...\n"
         << "  remmina-qtctl help session          # detailed AI-agent session workflow\n"
         << "  remmina-qtctl help mcp              # local MCP server configuration\n"
         << "  remmina-qtctl sftp shell <profile>\n"
         << "  remmina-qtctl sftp ls <profile> [remote-path]\n"
         << "  remmina-qtctl sftp stat <profile> <remote-path>\n"
         << "  remmina-qtctl sftp cat <profile> <remote-path>\n"
         << "  remmina-qtctl sftp get <profile> <remote-path> <local-path>\n"
         << "  remmina-qtctl sftp put <profile> <local-path> <remote-path>\n"
         << "  remmina-qtctl sftp mkdir <profile> <remote-path>\n"
         << "  remmina-qtctl sftp rm <profile> <remote-path>\n"
         << "  remmina-qtctl sftp cp <profile> <old-path> <new-path>\n"
         << "  remmina-qtctl sftp mv <profile> <old-path> <new-path>\n\n"
         << "Profiles are resolved from Remmina's data directory. Saved credentials\n"
         << "are obtained through the configured credential store by remmina-qt-askpass and are never\n"
         << "accepted as command-line arguments or printed by this tool.\n";
}

void printAgentHelp(const QString &topic)
{
    if (topic == QStringLiteral("mcp")) {
        qout << "Remmina Qt MCP server (local stdio, no TCP listener)\n\n"
             << "  command: remmina-qt-mcp\n"
             << "  transport: stdio (one JSON-RPC message per line)\n"
             << "  tools: profile_list, profile_show, session_list, session_view, session_send, session_key\n\n"
             << "Example MCP client configuration:\n"
             << "  {\"mcpServers\":{\"remmina-qt\":{\"command\":\"/path/to/remmina-qt-mcp\"}}}\n\n"
             << "Launch it only for AI clients you trust: session_send and session_key can\n"
             << "control the user's existing, authenticated remote terminal. No secrets\n"
             << "are exposed as MCP tools. GUI sessions require the same user/session D-Bus bus.\n";
        return;
    }
    qout << "AI AGENT GUIDE: controlling live Remmina Qt SSH sessions\n\n"
         << "1. Discover live GUI terminals: remmina-qtctl session list\n"
         << "2. Read the visible terminal: remmina-qtctl session view <session-id>\n"
         << "3. Type without execution: remmina-qtctl session send <session-id> -- 'command'\n"
         << "4. Execute with: remmina-qtctl session key <session-id> Enter\n"
         << "5. Inspect output with session view; use Ctrl+C to interrupt if required.\n\n"
         << "session list columns: SESSION, PROFILE, TITLE, STATE (tab-delimited).\n"
         << "IDs refer to existing GUI tabs and are ephemeral; ALWAYS rediscover\n"
         << "after a GUI restart. No new SSH connection is established.\n"
         << "session view reads ONLY the visible terminal screen, never scrollback.\n"
         << "session send is LITERAL, and never presses Enter automatically.\n"
         << "session key accepts Enter, Ctrl+C, Esc, Tab, arrows and F1-F35.\n"
         << "Requires a running Remmina Qt GUI on the SAME user's D-Bus session bus.\n"
         << "session send/key affect a real authenticated remote system; use carefully.\n\n"
         << "For independent one-shot operations, prefer: remmina-qtctl exec <profile> -- <command>\n"
         << "For a new independent PTY: remmina-qtctl pty <profile>\n"
         << "Never read or pass passwords/passphrases in commands or logs.\n"
         << "To expose these sessions to an MCP agent, see: remmina-qtctl help mcp\n";
}

int fail(const QString &message, int code = 2)
{
    qerr << "remmina-qtctl: " << message << '\n';
    return code;
}

QString executable(const char *overrideName, const QString &fallback)
{
    const QString override = qEnvironmentVariable(overrideName);
    if (!override.trimmed().isEmpty())
        return override.trimmed();
    return QStandardPaths::findExecutable(fallback);
}

void applyEnvironment(const QProcessEnvironment &environment)
{
    static const QStringList keys = {
        QStringLiteral("SSH_ASKPASS"),
        QStringLiteral("SSH_ASKPASS_REQUIRE"),
        QStringLiteral("REMMINA_PROFILE_PATH"),
        QStringLiteral("REMMINA_ASKPASS_NO_PROMPT")
    };
    for (const QString &key : keys) {
        if (environment.contains(key))
            qputenv(key.toLocal8Bit().constData(), environment.value(key).toLocal8Bit());
        else
            qunsetenv(key.toLocal8Bit().constData());
    }
}

int replaceProcess(const QString &program, const QStringList &arguments)
{
    if (program.isEmpty())
        return fail(QStringLiteral("required OpenSSH executable was not found"), 127);
#ifdef Q_OS_UNIX
    std::vector<QByteArray> storage;
    storage.reserve(size_t(arguments.size()) + 1);
    storage.push_back(QFile::encodeName(program));
    for (const QString &argument : arguments)
        storage.push_back(argument.toLocal8Bit());
    std::vector<char *> argv;
    argv.reserve(storage.size() + 1);
    for (QByteArray &item : storage)
        argv.push_back(item.data());
    argv.push_back(nullptr);
    ::execvp(argv.front(), argv.data());
    const int savedErrno = errno;
    qerr << "remmina-qtctl: unable to execute " << program << ": "
         << QString::fromLocal8Bit(std::strerror(savedErrno)) << '\n';
    return savedErrno == ENOENT ? 127 : 126;
#else
    QProcess process;
    process.setInputChannelMode(QProcess::ForwardedInputChannel);
    process.setProcessChannelMode(QProcess::ForwardedChannels);
    process.start(program, arguments);
    if (!process.waitForStarted())
        return fail(QStringLiteral("unable to start OpenSSH process"), 126);
    process.waitForFinished(-1);
    return process.exitCode();
#endif
}

bool loadSshProfile(const QString &selector, RemminaProfile *profile, QString *error)
{
    if (!findRemminaProfile(selector, profile, error))
        return false;
    if (!profileSupportsSsh(*profile)) {
        if (error)
            *error = QStringLiteral("selected profile is not an SSH/SFTP profile");
        return false;
    }
    return true;
}

bool prepareAuthentication(const RemminaProfile &profile, QString *error)
{
    const QString helper = askpassHelperPath();
    const bool passwordAuth = profile.sshAuth == 0 || profile.sshAuth == 5;
    if (passwordAuth) {
        if (!QFileInfo::exists(helper)) {
            if (error)
                *error = QStringLiteral("saved credential helper is unavailable");
            return false;
        }
        if (!profileSecretStored(profile, QByteArrayLiteral("password"))) {
            if (error)
                *error = QStringLiteral("no saved password is available for this profile");
            return false;
        }
    }
    applyEnvironment(sshEnvironmentForProfile(profile));
    return true;
}

QString buildRemoteCommand(QStringList command)
{
    if (!command.isEmpty() && command.constFirst() == QStringLiteral("--"))
        command.removeFirst();
    if (command.isEmpty())
        return {};
    if (command.size() == 1)
        return command.constFirst();
    QStringList quoted;
    quoted.reserve(command.size());
    for (const QString &part : std::as_const(command))
        quoted << shellQuote(part);
    return quoted.join(QLatin1Char(' '));
}

int runSshCommand(const RemminaProfile &profile, const QString &remoteCommand,
                  bool forceTty = false)
{
    QString error;
    if (!prepareAuthentication(profile, &error))
        return fail(error, 3);
    QStringList args = sshArgumentsForProfile(profile, forceTty, &error);
    if (!error.isEmpty())
        return fail(error);
    if (!remoteCommand.isEmpty())
        args << remoteCommand;
    return replaceProcess(executable("REMMINA_QT_SSH", QStringLiteral("ssh")), args);
}

int handleProfile(const QStringList &args)
{
    if (args.isEmpty())
        return fail(QStringLiteral("profile requires list or show"));
    if (args.constFirst() == QStringLiteral("list")) {
        const QVector<RemminaProfile> profiles = discoverRemminaProfiles();
        qout << "NAME\tPROTOCOL\tGROUP\n";
        for (const RemminaProfile &profile : profiles)
            qout << profile.name << '\t' << profile.protocol << '\t' << profile.group << '\n';
        return 0;
    }
    if (args.constFirst() == QStringLiteral("show")) {
        const bool details = args.size() == 3 && args.at(2) == QStringLiteral("--details");
        if (args.size() < 2 || args.size() > 3 || (args.size() == 3 && !details))
            return fail(QStringLiteral("profile show requires one profile selector and optional --details"));
        RemminaProfile profile;
        QString error;
        if (!findRemminaProfile(args.at(1), &profile, &error))
            return fail(error, 3);
        qout << "Name: " << profile.name << '\n'
             << "Protocol: " << profile.protocol << '\n'
             << "Group: " << profile.group << '\n';
        if (details) {
            qout << "Server: " << profile.server << '\n'
                 << "Username: " << profile.username << '\n';
        } else {
            qout << "Server: " << (profile.server.trimmed().isEmpty() ? "not-configured" : "configured") << '\n'
                 << "Username: " << (profile.username.trimmed().isEmpty() ? "not-configured" : "configured") << '\n';
        }
        qout << "Authentication: " << profileAuthenticationName(profile.sshAuth) << '\n';
        if (profile.sshAuth == 0 || profile.sshAuth == 5) {
            qout << "Credential source: configured credential store / askpass\n";
        } else if (profile.sshAuth == 1) {
            qout << "Private key: "
                 << (profile.sshPrivateKey.trimmed().isEmpty() ? "not-configured" : "configured")
                 << '\n'
                 << "Passphrase source: configured credential store / askpass if required\n";
        }
        return 0;
    }
    return fail(QStringLiteral("unknown profile subcommand: %1").arg(args.constFirst()));
}

int handleSession(const QStringList &args)
{
    if (args.isEmpty())
        return fail(QStringLiteral("session requires list, view, send or key"));

    QDBusInterface remote(QStringLiteral("org.remmina.RemminaQt"), QStringLiteral("/RemminaQt"),
                          QStringLiteral("org.remmina.RemminaQt"), QDBusConnection::sessionBus());
    if (!remote.isValid())
        return fail(QStringLiteral("Remmina Qt is not running or its D-Bus service is unavailable"), 4);

    const QString verb = args.constFirst();
    if (verb == QStringLiteral("list")) {
        if (args.size() != 1)
            return fail(QStringLiteral("session list accepts no extra arguments"));
        const QDBusReply<QStringList> reply = remote.call(QStringLiteral("agentSessionList"));
        if (!reply.isValid()) return fail(reply.error().message(), 4);
        qout << "SESSION\tPROFILE\tTITLE\tSTATE\n";
        for (const QString &line : reply.value()) qout << line << '\n';
        return 0;
    }

    if (args.size() < 2)
        return fail(QStringLiteral("session command requires a session id"));
    const QString id = args.at(1);

    if (verb == QStringLiteral("view")) {
        if (args.size() != 2)
            return fail(QStringLiteral("session view requires exactly one session id"));
        const QDBusReply<QStringList> sessions = remote.call(QStringLiteral("agentSessionList"));
        if (!sessions.isValid()) return fail(sessions.error().message(), 4);
        const QString prefix = id + QLatin1Char('\t');
        bool found = false;
        for (const QString &line : sessions.value()) {
            if (line.startsWith(prefix)) { found = true; break; }
        }
        if (!found) return fail(QStringLiteral("SSH session not found"), 5);
        const QDBusReply<QString> reply = remote.call(QStringLiteral("agentSessionView"), id);
        if (!reply.isValid()) return fail(reply.error().message(), 4);
        qout << reply.value();
        if (!reply.value().endsWith(QLatin1Char('\n'))) qout << '\n';
        return 0;
    }

    if (verb == QStringLiteral("send")) {
        QStringList textArgs = args.mid(2);
        if (!textArgs.isEmpty() && textArgs.constFirst() == QStringLiteral("--"))
            textArgs.removeFirst();
        if (textArgs.isEmpty())
            return fail(QStringLiteral("session send requires literal text"));
        const QString text = textArgs.size() == 1 ? textArgs.constFirst() : textArgs.join(QLatin1Char(' '));
        const QDBusReply<bool> reply = remote.call(QStringLiteral("agentSessionSend"), id, text);
        if (!reply.isValid()) return fail(reply.error().message(), 4);
        return reply.value() ? 0 : fail(QStringLiteral("SSH session not found"), 5);
    }

    if (verb == QStringLiteral("key")) {
        const QStringList keys = args.mid(2);
        if (keys.isEmpty())
            return fail(QStringLiteral("session key requires at least one key, e.g. Enter or Ctrl+C"));
        for (const QString &key : keys) {
            const QDBusReply<bool> reply = remote.call(QStringLiteral("agentSessionKey"), id, key);
            if (!reply.isValid()) return fail(reply.error().message(), 4);
            if (!reply.value()) return fail(QStringLiteral("session/key not found or unsupported key: %1").arg(key), 5);
        }
        return 0;
    }

    return fail(QStringLiteral("unknown session subcommand: %1").arg(verb));
}

int handleExec(const QStringList &args)
{
    if (args.size() < 2)
        return fail(QStringLiteral("exec requires a profile and a remote command"));
    RemminaProfile profile;
    QString error;
    if (!loadSshProfile(args.constFirst(), &profile, &error))
        return fail(error, 3);
    const QString remoteCommand = buildRemoteCommand(args.mid(1));
    if (remoteCommand.isEmpty())
        return fail(QStringLiteral("exec requires a remote command"));
    return runSshCommand(profile, remoteCommand);
}

int handleShell(const QStringList &args)
{
    if (args.size() != 1)
        return fail(QStringLiteral("shell requires exactly one profile selector"));
    RemminaProfile profile;
    QString error;
    if (!loadSshProfile(args.constFirst(), &profile, &error))
        return fail(error, 3);
    return runSshCommand(profile, QString(), true);
}

QString remoteFsCommand(const QString &verb, const QStringList &paths)
{
    if (verb == QStringLiteral("ls")) {
        const QString path = paths.isEmpty() ? QStringLiteral(".") : paths.constFirst();
        return QStringLiteral("ls -la -- ") + shellQuote(path);
    }
    if (verb == QStringLiteral("stat") && paths.size() == 1)
        return QStringLiteral("stat -- ") + shellQuote(paths.constFirst());
    if (verb == QStringLiteral("cat") && paths.size() == 1)
        return QStringLiteral("cat -- ") + shellQuote(paths.constFirst());
    if (verb == QStringLiteral("mkdir") && paths.size() == 1)
        return QStringLiteral("mkdir -p -- ") + shellQuote(paths.constFirst());
    if (verb == QStringLiteral("rm") && paths.size() == 1)
        return QStringLiteral("rm -- ") + shellQuote(paths.constFirst());
    if (verb == QStringLiteral("cp") && paths.size() == 2)
        return QStringLiteral("cp -a -- ") + shellQuote(paths.at(0)) + QLatin1Char(' ')
             + shellQuote(paths.at(1));
    if (verb == QStringLiteral("mv") && paths.size() == 2)
        return QStringLiteral("mv -- ") + shellQuote(paths.at(0)) + QLatin1Char(' ')
             + shellQuote(paths.at(1));
    return {};
}

int handleSftpShell(const RemminaProfile &profile)
{
    QString error;
    if (!prepareAuthentication(profile, &error))
        return fail(error, 3);
    QStringList arguments = sftpArgumentsForProfile(profile, &error);
    if (!error.isEmpty())
        return fail(error);
    const RemoteEndpoint endpoint = parseRemoteEndpoint(profile.server, 22);
    arguments << endpoint.host;
    return replaceProcess(executable("REMMINA_QT_SFTP", QStringLiteral("sftp")), arguments);
}

int handleTransfer(const RemminaProfile &profile, bool upload,
                   const QString &localPath, const QString &remotePath)
{
    QString error;
    if (!prepareAuthentication(profile, &error))
        return fail(error, 3);
    QStringList arguments = scpArgumentsForProfile(profile, &error);
    if (!error.isEmpty())
        return fail(error);
    const QString remote = scpRemoteTarget(profile, remotePath, &error);
    if (!error.isEmpty())
        return fail(error);
    if (upload)
        arguments << localPath << remote;
    else
        arguments << remote << localPath;
    return replaceProcess(executable("REMMINA_QT_SCP", QStringLiteral("scp")), arguments);
}

int handleSftp(const QStringList &args)
{
    if (args.size() < 2)
        return fail(QStringLiteral("sftp requires a subcommand and profile"));
    const QString verb = args.constFirst();
    RemminaProfile profile;
    QString error;
    if (!loadSshProfile(args.at(1), &profile, &error))
        return fail(error, 3);

    const QStringList rest = args.mid(2);
    if (verb == QStringLiteral("shell")) {
        if (!rest.isEmpty())
            return fail(QStringLiteral("sftp shell does not accept extra arguments"));
        return handleSftpShell(profile);
    }
    if (verb == QStringLiteral("get")) {
        if (rest.size() != 2)
            return fail(QStringLiteral("sftp get requires remote-path and local-path"));
        return handleTransfer(profile, false, rest.at(1), rest.at(0));
    }
    if (verb == QStringLiteral("put")) {
        if (rest.size() != 2)
            return fail(QStringLiteral("sftp put requires local-path and remote-path"));
        return handleTransfer(profile, true, rest.at(0), rest.at(1));
    }

    if (verb == QStringLiteral("ls") && rest.size() > 1)
        return fail(QStringLiteral("sftp ls accepts at most one remote path"));
    const QString command = remoteFsCommand(verb, rest);
    if (command.isEmpty())
        return fail(QStringLiteral("invalid arguments for sftp %1").arg(verb));
    return runSshCommand(profile, command);
}
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("remmina-qtctl"));
#ifdef REMMINA_QT_VERSION
    QCoreApplication::setApplicationVersion(QStringLiteral(REMMINA_QT_VERSION));
#else
    QCoreApplication::setApplicationVersion(QStringLiteral("0.18.0"));
#endif

    QStringList args = app.arguments();
    args.removeFirst();
    if (args.size() >= 2 && args.constFirst() == QStringLiteral("help") &&
        (args.at(1) == QStringLiteral("session") ||
         args.at(1) == QStringLiteral("agent") ||
         args.at(1) == QStringLiteral("mcp"))) {
        if (args.size() != 2) return fail(QStringLiteral("help accepts one topic"));
        printAgentHelp(args.at(1));
        return 0;
    }
    if (args.isEmpty() || args.constFirst() == QStringLiteral("--help") ||
        args.constFirst() == QStringLiteral("-h") || args.constFirst() == QStringLiteral("help")) {
        printUsage();
        return 0;
    }
    if (args.constFirst() == QStringLiteral("--version") ||
        args.constFirst() == QStringLiteral("-V")) {
        qout << QCoreApplication::applicationVersion() << '\n';
        return 0;
    }

    const QString command = args.takeFirst();
    if (command == QStringLiteral("profile"))
        return handleProfile(args);
    if (command == QStringLiteral("exec"))
        return handleExec(args);
    if (command == QStringLiteral("session"))
        return handleSession(args);
    if (command == QStringLiteral("shell") || command == QStringLiteral("pty") ||
        command == QStringLiteral("connect"))
        return handleShell(args);
    if (command == QStringLiteral("sftp"))
        return handleSftp(args);

    return fail(QStringLiteral("unknown command: %1").arg(command));
}
