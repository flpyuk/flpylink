// Local stdio MCP adapter for the FlpyLink profile and GUI-session APIs.
// No listening socket and no credential-lookup tool: the invoking agent inherits
// only the privileges of the desktop user who explicitly launches this process.
#include "runtimebasename.h"
#include "profileconnection.h"
#include "mcpoperations.h"
#include "agentfilelisting.h"
#include "macosruntime.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QProcess>
#include <QThread>
#include <QDir>
#include <QDBusError>
#include <QDBusInterface>
#include <QDBusReply>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QSocketNotifier>

#include <cerrno>
#include <cstdio>
#include <unistd.h>

namespace {
QJsonObject schema(const QStringList &required, const QJsonObject &properties)
{
    return {{QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), properties},
            {QStringLiteral("required"), QJsonArray::fromStringList(required)},
            {QStringLiteral("additionalProperties"), false}};
}

QJsonObject stringProperty(const QString &description)
{
    return {{QStringLiteral("type"), QStringLiteral("string")},
            {QStringLiteral("description"), description}};
}

QJsonObject tool(const QString &name, const QString &description,
                 const QJsonObject &input, bool readOnly)
{
    return {{QStringLiteral("name"), name},
            {QStringLiteral("description"), description},
            {QStringLiteral("inputSchema"), input},
            {QStringLiteral("annotations"),
             QJsonObject{{QStringLiteral("readOnlyHint"), readOnly},
                         {QStringLiteral("destructiveHint"), !readOnly},
                         {QStringLiteral("openWorldHint"), !readOnly}}}};
}

QJsonArray tools()
{
    const auto id = stringProperty(QStringLiteral("Managed SSH session ID from session_list or ssh_pty_start; rediscover after restarting the desktop host."));
    const auto profile = stringProperty(QStringLiteral("Name or path from profile_list. Uses FlpyLink saved profile and wallet; NEVER pass a password."));
    const auto remotePath = stringProperty(QStringLiteral("Remote Linux path. Spaces and shell metacharacters are quoted, not executed."));
    const auto timeout = QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                      {QStringLiteral("minimum"), 1000},
                                      {QStringLiteral("maximum"), 120000},
                                      {QStringLiteral("default"), 30000},
                                      {QStringLiteral("description"), QStringLiteral("Subprocess deadline in milliseconds (1..120 seconds); output capped at 256 KiB.")}};
    QJsonArray result = {
        tool(QStringLiteral("session_list"),
             QStringLiteral("List all managed desktop SSH sessions, both GUI and MCP origin, with source, input_owner, visibility, and state. Reuse an existing ID instead of opening a new connection."),
             schema({}, {}), true),
        tool(QStringLiteral("session_view"),
             QStringLiteral("Read the visible screen of one live SSH terminal; no scrollback or credentials."),
             schema({QStringLiteral("session_id")}, {{QStringLiteral("session_id"), id}}), true),
        tool(QStringLiteral("session_send"),
             QStringLiteral("Type literal text into the user's existing SSH terminal. Does NOT press Enter. Can affect remote systems."),
             schema({QStringLiteral("session_id"), QStringLiteral("text")},
                    {{QStringLiteral("session_id"), id},
                     {QStringLiteral("text"), stringProperty(QStringLiteral("Literal terminal input, at most 64 KiB. No implicit newline."))}}), false),
        tool(QStringLiteral("session_key"),
             QStringLiteral("Send one key into an existing SSH terminal, e.g. Enter, Ctrl+C, Tab, Escape."),
             schema({QStringLiteral("session_id"), QStringLiteral("key")},
                    {{QStringLiteral("session_id"), id},
                     {QStringLiteral("key"), stringProperty(QStringLiteral("Key name such as Enter or Ctrl+C."))}}), false),
        tool(QStringLiteral("profile_list"),
             QStringLiteral("Discover locally saved Remmina profiles; never returns passwords or passphrases."),
             schema({}, {}), true),
        tool(QStringLiteral("profile_show"),
             QStringLiteral("Inspect a saved profile by name or path; optionally expose non-secret host/user details."),
             schema({QStringLiteral("profile")},
                    {{QStringLiteral("profile"), stringProperty(QStringLiteral("Unique profile name or .remmina path."))},
                     {QStringLiteral("details"), QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                                                             {QStringLiteral("default"), false}}}}), true)
    };
    const auto tab = stringProperty(QStringLiteral("ID of the file tab from tab_list; AI file access must be enabled in that exact GUI tab."));
    const auto path = stringProperty(QStringLiteral("Remote path relative to file_agent_remote_root from this tab in tab_list. Use \".\" only when this operation supports the approved directory itself. Never pass an absolute path or URL."));
    const auto localFile = stringProperty(QStringLiteral("Absolute file path inside file_agent_local_root from tab_list. An automatic grant uses / as its root."));
    const auto flag = QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")}, {QStringLiteral("default"), false}};
    result.append(tool(QStringLiteral("tab_list"),
        QStringLiteral("List the actual visible remote tab model, including protocol, GUI order, file_agent_global (automatic root grant), file_agent_allowed and file_agent_local_allowed. Authorized file tabs also report file_agent_remote_root and, if approved, file_agent_local_root. Discovery does not grant access."),
        schema({}, {}), true));
    const auto pageSize = QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                      {QStringLiteral("minimum"), 1}, {QStringLiteral("maximum"), AgentFileListing::MaxPage},
                                      {QStringLiteral("default"), AgentFileListing::MaxPage}};
    result.append(tool(QStringLiteral("file_list"),
        QStringLiteral("List an approved FTP/SFTP directory (default: root). Poll file_status until completed. Pages contain 1..250 entries; pass next_offset to file_list_page with the same IDs. If truncated and omitted_entries>0, the snapshot is incomplete: use file_stat for known paths."),
        schema({QStringLiteral("tab_id")}, {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path},
                                            {QStringLiteral("page_size"), pageSize}}), true));
    result.append(tool(QStringLiteral("file_list_page"),
        QStringLiteral("Read a completed file_list snapshot immediately, without re-listing. Use the same tab_id and job_id, and offset=next_offset until has_more=false. If listing_expired, restart file_list. Never infer absence when omitted_entries>0."),
        schema({QStringLiteral("tab_id"), QStringLiteral("job_id"), QStringLiteral("offset")},
               {{QStringLiteral("tab_id"), tab},
                {QStringLiteral("job_id"), stringProperty(QStringLiteral("Completed file_list job ID in this tab."))},
                {QStringLiteral("offset"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                       {QStringLiteral("minimum"), 1},
                                                       {QStringLiteral("maximum"), AgentFileListing::MaxRows - 1}}}}), true));
    result.append(tool(QStringLiteral("file_stat"),
        QStringLiteral("Start a metadata query on a path in an authorized FTP/SFTP tab; use file_status for the result."),
        schema({QStringLiteral("tab_id"), QStringLiteral("remote_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path}}), true));
    result.append(tool(QStringLiteral("file_mkdir"),
        QStringLiteral("Create one directory in an authorized FTP/SFTP tab. The parent must exist. Use preview first to check the resolved destination."),
        schema({QStringLiteral("tab_id"), QStringLiteral("remote_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path}, {QStringLiteral("preview"), flag}}), false));
    for (const auto &name : {QStringLiteral("file_upload"), QStringLiteral("file_download")}) {
        result.append(tool(name,
            name == QStringLiteral("file_upload")
                ? QStringLiteral("Upload one local file to an authorized FTP/SFTP tab; no shell or mouse actions. Use preview first. Existing files are not overwritten unless overwrite is explicitly true.")
                : QStringLiteral("Download one remote file from an authorized FTP/SFTP tab. Use preview first. Existing local files are not overwritten unless overwrite is explicitly true."),
            schema({QStringLiteral("tab_id"), QStringLiteral("remote_path"), QStringLiteral("local_path")},
                {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path}, {QStringLiteral("local_path"), localFile},
                 {QStringLiteral("overwrite"), flag}, {QStringLiteral("preview"), flag}}), false));
    }
    result.append(tool(QStringLiteral("file_upload_tree"),
        QStringLiteral("Upload an approved local directory's contents into this FTP/SFTP tab. Use preview=true first; poll file_status with job_id and check local_path, resolved_remote_path and conflicts before applying. Cancel with file_cancel. Preserves empty folders, never deletes extras or follows symlinks, skips existing files unless overwrite=true."),
        schema({QStringLiteral("tab_id"), QStringLiteral("local_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path},
             {QStringLiteral("local_path"), stringProperty(QStringLiteral("Absolute local directory within the directory approved in this tab. The selected folder's contents are uploaded."))},
             {QStringLiteral("overwrite"), flag}, {QStringLiteral("preview"), flag}}), false));
    result.append(tool(QStringLiteral("file_download_tree"),
        QStringLiteral("Download this FTP/SFTP directory's contents into an approved local directory. Use preview=true first; poll file_status with job_id and check local_path, resolved_remote_path and conflicts before applying. Cancel with file_cancel. Preserves empty folders, never deletes extras or follows symlinks, skips existing files unless overwrite=true."),
        schema({QStringLiteral("tab_id"), QStringLiteral("local_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path},
             {QStringLiteral("local_path"), stringProperty(QStringLiteral("Absolute destination directory inside the directory approved in this tab. The selected remote directory's contents are downloaded into it."))},
             {QStringLiteral("overwrite"), flag}, {QStringLiteral("preview"), flag}}), false));
    for (const auto &name : {QStringLiteral("file_status"), QStringLiteral("file_cancel")}) {
        result.append(tool(name,
            name == QStringLiteral("file_status")
                ? QStringLiteral("Inspect a transfer, directory query or preview using the same tab_id and job_id. Poll while state is running; inspect the terminal result before applying changes. A partial result is not full success: inspect files_skipped_existing and errors_total.")
                : QStringLiteral("Cancel a file job in the same tab. Cancellation may leave partial remote or local data; check the destination."),
            schema({QStringLiteral("tab_id"), QStringLiteral("job_id")},
                {{QStringLiteral("tab_id"), tab}, {QStringLiteral("job_id"), stringProperty(QStringLiteral("Asynchronous job_id returned by a file tool."))}}),
            name == QStringLiteral("file_status")));
    }
    const QJsonObject ptyId{{QStringLiteral("session_id"),
                              stringProperty(QStringLiteral("ID from ssh_pty_start or session_list. Desktop-managed IDs are shared across clients; headless fallback IDs are process-local."))}};
    result.append(tool(QStringLiteral("ssh_exec"),
        QStringLiteral("Execute ONE remote shell command in a new SSH connection using a saved FlpyLink profile; noninteractive, not a GUI tab. Exit code, capped output and timeout returned. Remote commands may modify systems. Never transmit a password."),
        schema({QStringLiteral("profile"), QStringLiteral("command")},
               {{QStringLiteral("profile"), profile}, {QStringLiteral("command"), stringProperty(QStringLiteral("Remote shell command text, e.g. uname -a; run ONLY with user authorization when needed."))},
                {QStringLiteral("timeout_ms"), timeout}}), false));
    result.append(tool(QStringLiteral("ssh_pty_start"),
        QStringLiteral("Start a managed interactive SSH session from a saved profile without stealing focus. On a desktop it is visible in GUI Activity Sessions and survives MCP disconnect; explicitly close it when done. Without a desktop host this fails closed unless REMMINA_QT_HEADLESS_PTY=1 explicitly enables legacy, process-local PTYs."),
        schema({QStringLiteral("profile")}, {{QStringLiteral("profile"), profile}}), false));
    result.append(tool(QStringLiteral("ssh_pty_read"),
        QStringLiteral("Read up to 128 KiB of new retained text for an MCP-origin session using this client's own cursor; GUI-origin sessions use session_view. Returns state, exit_code (unknown=-1 for native desktop terminals), output and output_lost. GUI display is not drained."),
        schema({QStringLiteral("session_id")}, ptyId), true));
    result.append(tool(QStringLiteral("ssh_pty_write"),
        QStringLiteral("Write literal text to a managed SSH session (max 8192 bytes). Include a newline to execute. Rejected if the human has taken input control."),
        schema({QStringLiteral("session_id"), QStringLiteral("text")},
               {{QStringLiteral("session_id"), ptyId.value(QStringLiteral("session_id"))},
                {QStringLiteral("text"), stringProperty(QStringLiteral("Literal text; append \n to submit a shell command."))}}), false));
    result.append(tool(QStringLiteral("ssh_pty_close"),
        QStringLiteral("Close a managed SSH session and its terminal, or a headless fallback PTY. Rejected when the human owns input. Only close when authorized."),
        schema({QStringLiteral("session_id")}, ptyId), false));
    result.append(tool(QStringLiteral("session_close"),
        QStringLiteral("Close a managed SSH session (GUI or MCP origin). Rejected when the human owns input; only close when authorized."),
        schema({QStringLiteral("session_id")}, {{QStringLiteral("session_id"), id}}), false));
    result.append(tool(QStringLiteral("activity_list"),
        QStringLiteral("List current desktop-tracked noninteractive SSH/SFTP/SCP tasks without command content."), schema({}, {}), true));
    for (const QString &action : {QStringLiteral("ls"), QStringLiteral("stat"), QStringLiteral("cat"),
                                  QStringLiteral("mkdir"), QStringLiteral("rm")}) {
        const bool readOnly = action == QStringLiteral("ls") || action == QStringLiteral("stat") || action == QStringLiteral("cat");
        const QString detail = action == QStringLiteral("ls") ? QStringLiteral("List remote directory (ls -la); default path '.'")
            : action == QStringLiteral("stat") ? QStringLiteral("Stat remote file/directory")
            : action == QStringLiteral("cat") ? QStringLiteral("Read remote text file; output limited to 256 KiB; may contain sensitive remote content")
            : action == QStringLiteral("mkdir") ? QStringLiteral("Create remote directory and parents")
            : QStringLiteral("Delete a remote file (not recursive); confirm before destructive use");
        result.append(tool(QStringLiteral("sftp_") + action,
            QStringLiteral("FlpyLink remote SSH filesystem operation: ") + detail +
            QStringLiteral(". Uses remote shell tools via SSH, not SSHFS/FUSE. Noninteractive wallet authentication."),
            schema(action == QStringLiteral("ls") ? QStringList{QStringLiteral("profile")}
                                                  : QStringList{QStringLiteral("profile"), QStringLiteral("path")},
                {{QStringLiteral("profile"), profile}, {QStringLiteral("path"), remotePath},
                 {QStringLiteral("timeout_ms"), timeout}}), readOnly));
    }
    for (const QString &action : {QStringLiteral("cp"), QStringLiteral("mv"), QStringLiteral("get"), QStringLiteral("put")}) {
        const bool transfer = action == QStringLiteral("get") || action == QStringLiteral("put");
        const QString summary = action == QStringLiteral("cp") ? QStringLiteral("Remote-to-remote copy using cp -a; data stays on server")
            : action == QStringLiteral("mv") ? QStringLiteral("Remote-to-remote move using mv; data stays on server")
            : action == QStringLiteral("get") ? QStringLiteral("Explicit remote-to-local SCP download; destination is LOCAL path")
            : QStringLiteral("Explicit local-to-remote SCP upload; source is LOCAL path");
        result.append(tool(QStringLiteral("sftp_") + action,
            QStringLiteral("FlpyLink: ") + summary +
            QStringLiteral(". SCP transfers are synchronous and bounded to 120 seconds; for large files use another supported transfer method."),
            schema({QStringLiteral("profile"), QStringLiteral("source"), QStringLiteral("destination")},
                {{QStringLiteral("profile"), profile},
                 {QStringLiteral("source"), stringProperty(transfer ? QStringLiteral("get: REMOTE file; put: LOCAL file") : QStringLiteral("REMOTE source path"))},
                 {QStringLiteral("destination"), stringProperty(transfer ? QStringLiteral("get: LOCAL path; put: REMOTE path") : QStringLiteral("REMOTE destination path"))},
                 {QStringLiteral("timeout_ms"), timeout}}), false));
    }
    return result;
}

QJsonObject resultText(const QString &value, bool error = false)
{
    return {{QStringLiteral("content"),
             QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                    {QStringLiteral("text"), value}}}},
            {QStringLiteral("isError"), error}};
}

// The desktop process is the authority for interactive sessions. A desktop
// client must never silently create an independent PTY if that host fails.
bool graphicalEnvironment()
{
#if defined(Q_OS_MACOS)
    // An Aqua login does not export DISPLAY. Respect an explicitly offscreen
    // test, and only auto-start the host when a session bus is available.
    return qEnvironmentVariable("QT_QPA_PLATFORM") != QStringLiteral("offscreen") &&
           QDBusConnection::sessionBus().isConnected();
#else
    return !qEnvironmentVariableIsEmpty("DISPLAY") || !qEnvironmentVariableIsEmpty("WAYLAND_DISPLAY");
#endif
}

bool desktopHostPresent()
{
    auto bus = QDBusConnection::sessionBus();
    auto *iface = bus.interface();
    if (!bus.isConnected() || !iface) return false;
    const auto registered = iface->isServiceRegistered(QStringLiteral("org.remmina.RemminaQt"));
    return registered.isValid() && registered.value();
}

bool ensureDesktopHost()
{
    if (!desktopHostPresent()) {
        if (!graphicalEnvironment() || !QDBusConnection::sessionBus().isConnected()) return false;
        const QDir origin(QCoreApplication::applicationDirPath());
        QString app = origin.filePath(runtimeBaseName(QCoreApplication::applicationFilePath()));
#if defined(Q_OS_MACOS)
        if (!QFileInfo(app).isExecutable())
            app = origin.filePath(QStringLiteral("remmina-qt.app/Contents/MacOS/remmina-qt"));
#endif
        if (!QFileInfo(app).isExecutable()) return false;
        QProcess child;
        child.setProgram(app);
        child.setArguments({QStringLiteral("--session-manager")});
        // A GUI subprocess must never inherit the MCP JSON-RPC stdout pipe.
        child.setStandardInputFile(QProcess::nullDevice());
        child.setStandardOutputFile(QProcess::nullDevice());
        child.setStandardErrorFile(QProcess::nullDevice());
        if (!child.startDetached()) return false;
    }
    QElapsedTimer timer;
    timer.start();
    do {
        if (desktopHostPresent()) {
            QDBusInterface gui(QStringLiteral("org.remmina.RemminaQt"), QStringLiteral("/RemminaQt"),
                               QStringLiteral("org.remmina.RemminaQt"), QDBusConnection::sessionBus());
            if (gui.isValid()) return true;
        }
        QThread::msleep(40);
    } while (timer.elapsed() < 5000);
    return false;
}

QJsonObject runTool(const QString &name, const QJsonObject &args)
{
    if (name == QStringLiteral("profile_list")) {
        QJsonArray profiles;
        for (const RemminaProfile &profile : discoverRemminaProfiles()) {
            profiles.append(QJsonObject{{QStringLiteral("name"), profile.name},
                                        {QStringLiteral("protocol"), profile.protocol},
                                        {QStringLiteral("group"), profile.group}});
        }
        return resultText(QString::fromUtf8(QJsonDocument(profiles).toJson(QJsonDocument::Compact)));
    }
    if (name == QStringLiteral("profile_show")) {
        const QString selector = args.value(QStringLiteral("profile")).toString().trimmed();
        if (selector.isEmpty()) return resultText(QStringLiteral("profile is required"), true);
        RemminaProfile profile;
        QString error;
        if (!findRemminaProfile(selector, &profile, &error)) return resultText(error, true);
        QJsonObject out{{QStringLiteral("name"), profile.name},
                        {QStringLiteral("protocol"), profile.protocol},
                        {QStringLiteral("group"), profile.group},
                        {QStringLiteral("authentication"), profileAuthenticationName(profile.sshAuth)}};
        if (args.value(QStringLiteral("details")).toBool()) {
            out.insert(QStringLiteral("server"), profile.server);
            out.insert(QStringLiteral("username"), profile.username);
            out.insert(QStringLiteral("private_key_configured"), !profile.sshPrivateKey.isEmpty());
        }
        return resultText(QString::fromUtf8(QJsonDocument(out).toJson(QJsonDocument::Compact)));
    }

    if (name != QStringLiteral("session_list") &&
        name != QStringLiteral("session_view") &&
        name != QStringLiteral("session_send") &&
        name != QStringLiteral("session_key") &&
        name != QStringLiteral("session_close") &&
        name != QStringLiteral("ssh_pty_start") &&
        name != QStringLiteral("ssh_pty_read") &&
        name != QStringLiteral("ssh_pty_write") &&
        name != QStringLiteral("ssh_pty_close") &&
        name != QStringLiteral("activity_list"))
        return resultText(QStringLiteral("unknown tool"), true);

    QDBusInterface gui(QStringLiteral("org.remmina.RemminaQt"),
                       QStringLiteral("/RemminaQt"), QStringLiteral("org.remmina.RemminaQt"),
                       QDBusConnection::sessionBus());
    if (!gui.isValid())
        return resultText(QStringLiteral("FlpyLink GUI is not running on this user's session bus"), true);

    if (name == QStringLiteral("ssh_pty_start")) {
        const QString profile = args.value(QStringLiteral("profile")).toString().trimmed();
        if (profile.isEmpty()) return resultText(QStringLiteral("profile is required"), true);
        const QDBusReply<QString> reply = gui.call(QStringLiteral("agentSessionStart"), profile);
        if (!reply.isValid()) return resultText(reply.error().message(), true);
        const auto data = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        return data.contains(QStringLiteral("error")) ? resultText(data.value(QStringLiteral("error")).toString(), true)
            : resultText(reply.value(), data.isEmpty());
    }
    if (name == QStringLiteral("activity_list")) {
        const QDBusReply<QStringList> reply = gui.call(QStringLiteral("agentTaskList"));
        if (!reply.isValid()) return resultText(reply.error().message(), true);
        QJsonArray tasks;
        for (const auto &line : reply.value()) {
            const auto f = line.split(QLatin1Char('\t'));
            if (f.size() != 3) continue;
            tasks.append(QJsonObject{{QStringLiteral("id"), f.at(0)},
                                     {QStringLiteral("profile"), f.at(1)},
                                     {QStringLiteral("kind"), f.at(2)}});
        }
        return resultText(QString::fromUtf8(QJsonDocument(tasks).toJson(QJsonDocument::Compact)));
    }
    const QDBusReply<QStringList> listed = gui.call(QStringLiteral("agentSessionList"));
    if (!listed.isValid()) return resultText(listed.error().message(), true);
    if (name == QStringLiteral("session_list")) {
        QJsonArray sessions;
        for (const QString &line : listed.value()) {
            const QStringList fields = line.split(QLatin1Char('\t'));
            if (fields.size() < 4) continue;
            sessions.append(QJsonObject{{QStringLiteral("id"), fields.at(0)},
                                        {QStringLiteral("profile"), fields.at(1)},
                                        {QStringLiteral("title"), fields.at(2)},
                                        {QStringLiteral("state"), fields.at(3)},
                                        {QStringLiteral("source"), fields.value(4, QStringLiteral("gui"))},
                                        {QStringLiteral("input_owner"), fields.value(5, QStringLiteral("shared"))},
                                        {QStringLiteral("visibility"), fields.value(6, QStringLiteral("visible"))}});
        }
        return resultText(QString::fromUtf8(QJsonDocument(sessions).toJson(QJsonDocument::Compact)));
    }
    const QString id = args.value(QStringLiteral("session_id")).toString();
    if (id.isEmpty()) return resultText(QStringLiteral("session_id is required"), true);
    bool found = false;
    for (const QString &line : listed.value()) {
        if (line.startsWith(id + QLatin1Char('\t'))) { found = true; break; }
    }
    if (!found) return resultText(QStringLiteral("SSH session not found; call session_list again"), true);

    if (name == QStringLiteral("ssh_pty_read")) {
        const QDBusReply<QString> reply = gui.call(QStringLiteral("agentSessionRead"), id, args.value(QStringLiteral("_cursor")).toInteger());
        if (!reply.isValid()) return resultText(reply.error().message(), true);
        const auto data = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        return data.contains(QStringLiteral("error")) ? resultText(data.value(QStringLiteral("error")).toString(), true)
            : resultText(reply.value(), data.isEmpty());
    }
    if (name == QStringLiteral("ssh_pty_close") || name == QStringLiteral("session_close")) {
        const QDBusReply<bool> reply = gui.call(QStringLiteral("agentSessionClose"), id);
        return !reply.isValid() ? resultText(reply.error().message(), true)
            : reply.value() ? resultText(QStringLiteral("Session closed"))
                            : resultText(QStringLiteral("Session unavailable or human owns input"), true);
    }
    if (name == QStringLiteral("ssh_pty_write")) {
        const QString value = args.value(QStringLiteral("text")).toString();
        const auto bytes = value.toUtf8().size();
        if (bytes < 1 || bytes > 8192) return resultText(QStringLiteral("text must be 1..8192 UTF-8 bytes"), true);
        const QDBusReply<bool> reply = gui.call(QStringLiteral("agentSessionSend"), id, value);
        if (!reply.isValid()) return resultText(reply.error().message(), true);
        if (!reply.value()) return resultText(QStringLiteral("Session closed or human owns input"), true);
        return resultText(QString::fromUtf8(QJsonDocument(QJsonObject{{QStringLiteral("bytes_written"), int(bytes)}}).toJson(QJsonDocument::Compact)));
    }
    if (name == QStringLiteral("session_view")) {
        const QDBusReply<QString> reply = gui.call(QStringLiteral("agentSessionView"), id);
        return reply.isValid() ? resultText(reply.value())
                               : resultText(reply.error().message(), true);
    }
    if (name == QStringLiteral("session_send")) {
        const QString value = args.value(QStringLiteral("text")).toString();
        if (value.isEmpty() || value.toUtf8().size() > 65536)
            return resultText(QStringLiteral("text must be between 1 and 65536 UTF-8 bytes"), true);
        const QDBusReply<bool> reply = gui.call(QStringLiteral("agentSessionSend"), id, value);
        return !reply.isValid() ? resultText(reply.error().message(), true)
             : reply.value() ? resultText(QStringLiteral("Text sent. Use session_key with Enter to execute."))
                             : resultText(QStringLiteral("Session closed or human owns input"), true);
    }
    const QString key = args.value(QStringLiteral("key")).toString();
    if (key.isEmpty()) return resultText(QStringLiteral("key is required"), true);
    const QDBusReply<bool> reply = gui.call(QStringLiteral("agentSessionKey"), id, key);
    return !reply.isValid() ? resultText(reply.error().message(), true)
         : reply.value() ? resultText(QStringLiteral("Key sent"))
                         : resultText(QStringLiteral("Session closed, human owns input, or unsupported key"), true);
}

class McpServer final : public QObject {
public:
    explicit McpServer(QObject *parent = nullptr) : QObject(parent), notifier(STDIN_FILENO, QSocketNotifier::Read, this)
    {
        connect(&notifier, &QSocketNotifier::activated, this, [this] { readInput(); });
    }

private:
    McpOperations remoteOperations;
    QSocketNotifier notifier;
    QByteArray pending;
    QHash<QString, qint64> sessionReadOffsets;

    QJsonObject callTool(const QString &name, const QJsonObject &args)
    {
        if (name == QStringLiteral("tab_list") || name.startsWith(QStringLiteral("file_"))) {
            const bool listingTabs = name == QStringLiteral("tab_list");
            const auto diagnosed = [](const QString &message, const QString &code) {
                auto result = resultText(message, true);
                result.insert(QStringLiteral("structuredContent"),
                              QJsonObject{{QStringLiteral("ok"), false},
                                          {QStringLiteral("error"), message},
                                          {QStringLiteral("reason_code"), code}});
                return result;
            };
            const auto dbusFailure = [&](const QDBusError &err) {
                if (err.type() == QDBusError::UnknownMethod)
                    return diagnosed(QStringLiteral("The running GUI does not expose this file-tab API. Check that the GUI and MCP helper are from the same release; reopen the GUI if just updated."),
                                     QStringLiteral("file_tab_api_unavailable"));
                return diagnosed(QStringLiteral("The GUI did not respond to the file-tab request. Check that FlpyLink is open in this desktop session before retrying."),
                                 QStringLiteral("desktop_unreachable"));
            };
            if (!desktopHostPresent()) {
                if (listingTabs) {
                    auto result = resultText(QStringLiteral("[]"));
                    result.insert(QStringLiteral("structuredContent"),
                                  QJsonObject{{QStringLiteral("tabs"), QJsonArray{}},
                                              {QStringLiteral("reason_code"), QStringLiteral("desktop_unavailable")}});
                    return result;
                }
                return diagnosed(QStringLiteral("FlpyLink GUI is not available on the current desktop session. Open FlpyLink in the same desktop account and call tab_list again."),
                                 QStringLiteral("desktop_unavailable"));
            }
            QDBusInterface gui(QStringLiteral("org.remmina.RemminaQt"), QStringLiteral("/RemminaQt"),
                               QStringLiteral("org.remmina.RemminaQt"), QDBusConnection::sessionBus());
            gui.setTimeout(5000);
            if (name == QStringLiteral("tab_list")) {
                const QDBusReply<QStringList> reply = gui.call(QStringLiteral("agentTabList"));
                if (!reply.isValid()) return dbusFailure(reply.error());
                QJsonArray rows;
                for (const QString &row : reply.value()) {
                    const auto entry = QJsonDocument::fromJson(row.toUtf8());
                    if (entry.isObject()) rows.append(entry.object());
                }
                auto result = resultText(QString::fromUtf8(QJsonDocument(rows).toJson(QJsonDocument::Compact)));
                result.insert(QStringLiteral("structuredContent"), QJsonObject{{QStringLiteral("tabs"), rows}});
                return result;
            }
            const auto tabId = args.value(QStringLiteral("tab_id")).toString();
            if (tabId.isEmpty() || tabId.size() > 200)
                return resultText(QStringLiteral("A valid tab_id from tab_list is required."), true);
            QJsonObject clean;
            if (name == QStringLiteral("file_list") && args.contains(QStringLiteral("page_size"))) {
                const int size = args.value(QStringLiteral("page_size")).toInt(-1);
                if (size < 1 || size > AgentFileListing::MaxPage)
                    return diagnosed(QStringLiteral("page_size must be an integer from 1 to 250."), QStringLiteral("invalid_page_size"));
                clean.insert(QStringLiteral("page_size"), size);
            }
            if (name == QStringLiteral("file_list_page")) {
                const auto job = args.value(QStringLiteral("job_id")).toString();
                const int offset = args.value(QStringLiteral("offset")).toInt(-1);
                if (job.isEmpty() || job.size() > 200)
                    return diagnosed(QStringLiteral("A completed file_list job_id is required."), QStringLiteral("invalid_job_id"));
                if (offset < 1 || offset >= AgentFileListing::MaxRows)
                    return diagnosed(QStringLiteral("Use the next_offset returned by the previous page."), QStringLiteral("invalid_offset"));
                clean.insert(QStringLiteral("offset"), offset);
            }
            for (const auto &key : {QStringLiteral("remote_path"), QStringLiteral("local_path"),
                                    QStringLiteral("job_id"), QStringLiteral("preview"), QStringLiteral("overwrite")}) {
                if (!args.contains(key)) continue;
                if ((key == QStringLiteral("preview") || key == QStringLiteral("overwrite")) && !args.value(key).isBool())
                    return resultText(QStringLiteral("preview and overwrite flags must be booleans."), true);
                if ((key == QStringLiteral("remote_path") || key == QStringLiteral("local_path")) && !args.value(key).isString())
                    return diagnosed(QStringLiteral("Use a string for %1. Omit remote_path only when the approved directory is intended.").arg(key),
                                     key == QStringLiteral("remote_path") ? QStringLiteral("invalid_remote_path") : QStringLiteral("invalid_local_path"));
                clean.insert(key, args.value(key));
            }
            const QDBusReply<QString> reply = gui.call(QStringLiteral("agentFileTabOperation"), tabId, name,
                QString::fromUtf8(QJsonDocument(clean).toJson(QJsonDocument::Compact)));
            if (!reply.isValid()) return dbusFailure(reply.error());
            const auto parsed = QJsonDocument::fromJson(reply.value().toUtf8());
            if (!parsed.isObject()) return resultText(QStringLiteral("Invalid response from the file tab."), true);
            auto payload = parsed.object();
            QString body = reply.value();
            if ((name == QStringLiteral("file_upload_tree") || name == QStringLiteral("file_download_tree") ||
                 name == QStringLiteral("file_list_page")) &&
                payload.value(QStringLiteral("ok")).isBool() &&
                !payload.value(QStringLiteral("ok")).toBool() &&
                payload.value(QStringLiteral("error")).toString() == QStringLiteral("Unknown file operation.") &&
                !payload.contains(QStringLiteral("reason_code"))) {
                const auto message = QStringLiteral("The running GUI does not support this file operation. Check that the GUI and MCP helper are from the same release; reopen the GUI if just updated.");
                payload.insert(QStringLiteral("reason_code"), QStringLiteral("file_tab_operation_unavailable"));
                payload.insert(QStringLiteral("error"), message);
                body = QString::fromUtf8(QJsonDocument(payload).toJson(QJsonDocument::Compact));
            }
            auto result = resultText(body, !payload.value(QStringLiteral("ok")).toBool());
            result.insert(QStringLiteral("structuredContent"), payload);
            return result;
        }
        if (name == QStringLiteral("ssh_pty_start")) {
            if (desktopHostPresent() || graphicalEnvironment()) {
                if (!ensureDesktopHost())
                    return resultText(QStringLiteral("Cannot reach desktop Session Manager; refusing to create an invisible SSH session"), true);
                return runTool(name, args);
            }
            if (qEnvironmentVariableIntValue("REMMINA_QT_HEADLESS_PTY") == 1)
                return remoteOperations.call(name, args);
            return resultText(QStringLiteral("No desktop Session Manager available. Start FlpyLink in the desktop session; for intentional headless-only work set REMMINA_QT_HEADLESS_PTY=1 or use ssh_exec."), true);
        }
        if (name == QStringLiteral("ssh_pty_read") || name == QStringLiteral("ssh_pty_write") ||
            name == QStringLiteral("ssh_pty_close")) {
            const QString id = args.value(QStringLiteral("session_id")).toString();
            if (id.startsWith(QStringLiteral("pty-"))) return remoteOperations.call(name, args);
            if (name == QStringLiteral("ssh_pty_read")) {
                auto query = args;
                query.insert(QStringLiteral("_cursor"), sessionReadOffsets.value(id, 0));
                const auto result = runTool(name, query);
                if (!result.value(QStringLiteral("isError")).toBool()) {
                    const auto payload = result.value(QStringLiteral("content")).toArray().at(0).toObject();
                    const auto data = QJsonDocument::fromJson(payload.value(QStringLiteral("text")).toString().toUtf8()).object();
                    if (data.contains(QStringLiteral("next_offset"))) {
                        if (sessionReadOffsets.size() >= 128 && !sessionReadOffsets.contains(id)) sessionReadOffsets.clear();
                        sessionReadOffsets.insert(id, data.value(QStringLiteral("next_offset")).toInteger());
                    }
                } else sessionReadOffsets.remove(id);
                return result;
            }
            const auto result = runTool(name, args);
            if (name == QStringLiteral("ssh_pty_close") && !result.value(QStringLiteral("isError")).toBool())
                sessionReadOffsets.remove(id);
            return result;
        }
        if (name == QStringLiteral("session_close") && args.value(QStringLiteral("session_id")).toString().startsWith(QStringLiteral("pty-")))
            return remoteOperations.call(QStringLiteral("ssh_pty_close"), args);
        if (name == QStringLiteral("session_list")) {
            if (!desktopHostPresent() && !graphicalEnvironment())
                return remoteOperations.listPtys();
            if (!desktopHostPresent()) return resultText(QStringLiteral("[]"));
            return runTool(name, args);
        }
        if (name == QStringLiteral("activity_list") && !desktopHostPresent())
            return resultText(QStringLiteral("[]"));
        if (!McpOperations::supports(name)) return runTool(name, args);
        // Temporary operations remain noninteractive and bounded. Track metadata
        // in the desktop host, never remote command text or credentials.
        QString taskId;
        if ((desktopHostPresent() || graphicalEnvironment()) && ensureDesktopHost()) {
            QDBusInterface gui(QStringLiteral("org.remmina.RemminaQt"), QStringLiteral("/RemminaQt"),
                               QStringLiteral("org.remmina.RemminaQt"), QDBusConnection::sessionBus());
            const QDBusReply<QString> task = gui.call(QStringLiteral("agentTaskStart"), name,
                args.value(QStringLiteral("profile")).toString());
            if (task.isValid()) taskId = task.value();
        }
        const auto result = remoteOperations.call(name, args);
        if (!taskId.isEmpty()) {
            QDBusInterface gui(QStringLiteral("org.remmina.RemminaQt"), QStringLiteral("/RemminaQt"),
                               QStringLiteral("org.remmina.RemminaQt"), QDBusConnection::sessionBus());
            gui.call(QDBus::NoBlock, QStringLiteral("agentTaskFinish"), taskId);
        }
        return result;
    }

    static void writeJson(const QJsonObject &message)
    {
        const QByteArray bytes = QJsonDocument(message).toJson(QJsonDocument::Compact) + '\n';
        std::fwrite(bytes.constData(), 1, size_t(bytes.size()), stdout);
        std::fflush(stdout);
    }

    static void reply(const QJsonValue &id, const QJsonObject &result)
    {
        writeJson({{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                   {QStringLiteral("id"), id}, {QStringLiteral("result"), result}});
    }

    static void error(const QJsonValue &id, int code, const QString &message)
    {
        writeJson({{QStringLiteral("jsonrpc"), QStringLiteral("2.0")},
                   {QStringLiteral("id"), id},
                   {QStringLiteral("error"), QJsonObject{{QStringLiteral("code"), code},
                                                        {QStringLiteral("message"), message}}}});
    }

    void handleLine(const QByteArray &line)
    {
        QJsonParseError parseError;
        const auto document = QJsonDocument::fromJson(line, &parseError);
        if (parseError.error != QJsonParseError::NoError || !document.isObject()) {
            error(QJsonValue::Null, -32700, QStringLiteral("Invalid JSON-RPC request"));
            return;
        }
        const QJsonObject request = document.object();
        const QJsonValue id = request.value(QStringLiteral("id"));
        const bool notification = id.isUndefined();
        if (request.value(QStringLiteral("jsonrpc")).toString() != QStringLiteral("2.0") ||
            !request.value(QStringLiteral("method")).isString() ||
            (!notification && !id.isString() && !id.isDouble())) {
            if (!notification) error(id, -32600, QStringLiteral("Invalid JSON-RPC envelope"));
            return;
        }
        if (notification) return;
        const QString method = request.value(QStringLiteral("method")).toString();
        const QJsonObject params = request.value(QStringLiteral("params")).toObject();
        if (method == QStringLiteral("initialize")) {
            const QString requested = params.value(QStringLiteral("protocolVersion")).toString();
            const QString selected = (requested == QStringLiteral("2024-11-05") ||
                                      requested == QStringLiteral("2025-03-26") ||
                                      requested == QStringLiteral("2025-06-18") ||
                                      requested == QStringLiteral("2025-11-25"))
                ? requested : QStringLiteral("2025-11-25");
            reply(id, {{QStringLiteral("protocolVersion"), selected},
                       {QStringLiteral("capabilities"), QJsonObject{{QStringLiteral("tools"), QJsonObject{}}}},
                       {QStringLiteral("instructions"), QStringLiteral("This is FlpyLink, not upstream GTK Remmina. MCP is the sole AI bridge. Discover tools/list; discover and reuse GUI and MCP sessions via session_list/view/send/key. ssh_pty_start creates a shared desktop-managed session without opening a foreground window; explicitly close when finished. Human input ownership is authoritative. ssh_exec and sftp_* are separate bounded tasks, listed by activity_list. Only explicitly opted-in headless PTYs remain process-local; normal desktop clients never silently fall back. Use tab_list to select the matching FTP/SFTP tab and check its file_agent_allowed and approved root fields; use file_* only for that tab. For invalid_remote_path or invalid_local_path, check paths against those roots; do not request new grants for typos. desktop_unavailable is not a missing file grant. If a tool is missing, check tools/list and match GUI/helper releases; use file_upload_tree or file_download_tree for a directory, not per-file polling; if permission is off, ask once for File → Allow AI file transfers… (文件 → 允许 AI 传输文件…) in the matching tab. Global AI access automatically grants both roots (/) for open and new file tabs unless revoked. Use existing grants without asking again. For manual grants, use Review or change (AI 传输已授权 · 查看或更改…) to review the scope. The user confirms the displayed remote and selected local directories together; reuse that grant for both uploads and downloads within scope. Old sftp_* remain SSH-shell/SCP compatibility commands, not a way to continue after a live-tab grant is denied. Passwords never appear as tool arguments or results; wallet-only, fail closed. Use remote cp/mv to avoid local relay. Only send commands or modify files when authorized. Same local user/D-Bus session required for GUI tools.")},
                       {QStringLiteral("serverInfo"), QJsonObject{{QStringLiteral("name"), QStringLiteral("FlpyLink")},
                                                                  {QStringLiteral("version"), QCoreApplication::applicationVersion()}}}});
        } else if (method == QStringLiteral("ping")) {
            reply(id, {});
        } else if (method == QStringLiteral("tools/list")) {
            reply(id, {{QStringLiteral("tools"), tools()}});
        } else if (method == QStringLiteral("tools/call")) {
            const QString name = params.value(QStringLiteral("name")).toString();
            if (name.isEmpty() || !params.value(QStringLiteral("arguments")).isUndefined() &&
                !params.value(QStringLiteral("arguments")).isObject()) {
                error(id, -32602, QStringLiteral("Invalid tool arguments"));
                return;
            }
            const QJsonObject args = params.value(QStringLiteral("arguments")).toObject();
            reply(id, callTool(name, args));
        } else {
            error(id, -32601, QStringLiteral("Method not found"));
        }
    }

    void readInput()
    {
        char chunk[8192];
        const ssize_t n = ::read(STDIN_FILENO, chunk, sizeof(chunk));
        if (n == 0) { QCoreApplication::quit(); return; }
        if (n < 0) {
            if (errno != EINTR && errno != EAGAIN) QCoreApplication::quit();
            return;
        }
        pending.append(chunk, qsizetype(n));
        if (pending.size() > 1024 * 1024) { QCoreApplication::quit(); return; }
        while (true) {
            const qsizetype pos = pending.indexOf('\n');
            if (pos < 0) break;
            const QByteArray line = pending.left(pos).trimmed();
            pending.remove(0, pos + 1);
            if (!line.isEmpty()) handleLine(line);
        }
    }
};
} // namespace

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
#if defined(Q_OS_MACOS)
    FlpyMacRuntime::prepare();
#endif
    app.setApplicationName(runtimeBaseName(app.applicationFilePath()) + QStringLiteral("-mcp"));
#ifdef REMMINA_QT_VERSION
    app.setApplicationVersion(QStringLiteral(REMMINA_QT_VERSION));
#else
    app.setApplicationVersion(QStringLiteral("0.20.0"));
#endif
    McpServer server;
    return app.exec();
}
