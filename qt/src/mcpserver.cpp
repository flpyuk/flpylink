// Local stdio MCP adapter for the FlpyLink profile and GUI-session APIs.
// No listening socket and no credential-lookup tool: the invoking agent inherits
// only the privileges of the desktop user who explicitly launches this process.
#include "runtimebasename.h"
#include "profileconnection.h"
#include "mcpoperations.h"
#include "mcpdesktop.h"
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

#include <algorithm>
#include <cerrno>
#include <cstdio>
#include <unistd.h>

namespace {
QJsonObject schema(const QStringList &required, QJsonObject properties)
{
    for (const auto &key : required) {
        auto rule = properties.value(key).toObject();
        if (rule.value(QStringLiteral("type")) == QStringLiteral("string")) {
            rule.insert(QStringLiteral("minLength"), 1);
            properties.insert(key, rule);
        }
    }
    return {{QStringLiteral("type"), QStringLiteral("object")},
            {QStringLiteral("properties"), properties},
            {QStringLiteral("required"), QJsonArray::fromStringList(required)},
            {QStringLiteral("additionalProperties"), false}};
}

QJsonObject stringProperty(const QString &description, int maxLength = 0)
{
    QJsonObject property{{QStringLiteral("type"), QStringLiteral("string")},
                         {QStringLiteral("description"), description}};
    if (maxLength > 0) property.insert(QStringLiteral("maxLength"), maxLength);
    return property;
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

QJsonArray toolDefinitions()
{
    const auto id = stringProperty(QStringLiteral("Managed SSH session ID from session_list, session_open or ssh_pty_start. Rediscover after restarting the desktop host."));
    const auto profile = stringProperty(QStringLiteral("Unique SSH/SFTP name from profile_list or known .remmina path. Never pass a password."));
    const auto remotePath = stringProperty(QStringLiteral("Remote Linux path. Spaces and shell metacharacters are quoted, not executed."));
    const auto timeout = QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                      {QStringLiteral("minimum"), 1000},
                                      {QStringLiteral("maximum"), 120000},
                                      {QStringLiteral("default"), 30000},
                                      {QStringLiteral("description"), QStringLiteral("Subprocess deadline in milliseconds (1..120 seconds); output capped at 256 KiB.")}};
    QJsonArray result = {
        tool(QStringLiteral("session_list"),
             QStringLiteral("List SSH sessions with source, input_owner, visibility and state. Reuse an existing ID. For source=mcp-headless use ssh_pty_read/write in this client. For desktop sessions use session_view/send/key."),
             schema({}, {}), true),
        tool(QStringLiteral("session_open"),
             QStringLiteral("Open an authorized saved SSH, SFTP, FTP, RDP or VNC profile on the desktop. Check tab_list first. Matching file tabs keep their grants. If credentials are missing, state=awaiting_confirmation means the user must decide in FlpyLink. Poll session_open_status with request_id. An opened tab returns tab_id, protocol and for SSH only session_id. Verify login with session_view or check file_session_ready and grants in tab_list. Remote desktops are for the user to operate."),
             schema({QStringLiteral("profile")},
                    {{QStringLiteral("profile"), stringProperty(QStringLiteral("Exact unique name from profile_list or absolute .remmina path in a saved profile directory. Never send credentials."), 4096)}}), false),
        tool(QStringLiteral("session_open_status"),
             QStringLiteral("Read a pending session_open decision. Poll every few seconds while awaiting_confirmation. The user alone can approve or decline in FlpyLink. Stop on decline or timeout. Once a tab opens, check login separately."),
             schema({QStringLiteral("request_id")},
                    {{QStringLiteral("request_id"), stringProperty(QStringLiteral("Opaque request_id from session_open."), 64)}}), true),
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
                     {QStringLiteral("key"), stringProperty(QStringLiteral("One character, Enter, Escape, Tab, Space, Backspace, Delete, Insert, arrows (Up, Down, Left, Right), Home, End, PageUp, PageDown or F1..F35. Prefix Ctrl+, Alt+ or Shift+, e.g. Ctrl+C."))}}), false),
        tool(QStringLiteral("profile_list"),
             QStringLiteral("Find saved profiles by name, group and protocol. Returns only those fields. Combine filters, e.g. query='prod east' and protocol='SSH'."),
             schema({}, {{QStringLiteral("query"), stringProperty(QStringLiteral("Every space-separated term must match part of the name, group or protocol, ignoring case."))},
                         {QStringLiteral("protocol"), stringProperty(QStringLiteral("Exact protocol, ignoring case, e.g. SSH or SFTP. Omit for all protocols."))}}), true),
        tool(QStringLiteral("profile_show"),
             QStringLiteral("Inspect a saved profile by name or path; optionally expose non-secret host/user details."),
             schema({QStringLiteral("profile")},
                    {{QStringLiteral("profile"), stringProperty(QStringLiteral("Unique profile name or .remmina path."))},
                     {QStringLiteral("details"), QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                                                             {QStringLiteral("default"), false}}}}), true)
    };
    const auto tab = stringProperty(QStringLiteral("ID of the file tab from tab_list; AI file access must be enabled in that exact GUI tab."), 200);
    const auto path = stringProperty(QStringLiteral("Relative to file_agent_remote_root in tab_list. Use a name like assets/logo.png. No absolute paths, URLs or .. segments."));
    auto directory = stringProperty(QStringLiteral("Directory relative to file_agent_remote_root in tab_list. Omit or use '.' for that root. No absolute paths, URLs or .. segments."));
    directory.insert(QStringLiteral("default"), QStringLiteral("."));
    const auto localFile = stringProperty(QStringLiteral("Absolute file path inside file_agent_local_root from tab_list. An automatic grant uses / as its root."));
    const auto flag = [](const QString &description) {
        return QJsonObject{{QStringLiteral("type"), QStringLiteral("boolean")},
                           {QStringLiteral("default"), false}, {QStringLiteral("description"), description}};
    };
    const auto preview = flag(QStringLiteral("Set true to check paths without writing. Omit or set false to apply."));
    const auto overwrite = flag(QStringLiteral("Set true only when replacing existing files is authorized."));
    result.append(tool(QStringLiteral("tab_list"),
        QStringLiteral("List remote tabs in GUI order with tab_id, protocol, origin and visibility. user_confirmed means the user accepted an AI request locally. When file_session_ready is present, wait for true. Check file_agent_global (automatic root grant), file_agent_allowed and file_agent_local_allowed. Authorized file tabs report file_agent_remote_root and, if approved, file_agent_local_root. Discovery does not grant access."),
        schema({}, {}), true));
    const auto pageSize = QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                      {QStringLiteral("minimum"), 1}, {QStringLiteral("maximum"), AgentFileListing::MaxPage},
                                      {QStringLiteral("default"), AgentFileListing::MaxPage}};
    result.append(tool(QStringLiteral("file_list"),
        QStringLiteral("List an approved FTP/SFTP directory (default: root). Poll file_status until completed. Pages contain 1..250 entries; pass next_offset to file_list_page with the same IDs. If truncated and omitted_entries>0, the snapshot is incomplete: use file_stat for known paths."),
        schema({QStringLiteral("tab_id")}, {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), directory},
                                            {QStringLiteral("page_size"), pageSize}}), true));
    result.append(tool(QStringLiteral("file_list_page"),
        QStringLiteral("Read a completed file_list snapshot immediately, without re-listing. Use the same tab_id and job_id, and offset=next_offset until has_more=false. If listing_expired, restart file_list. Never infer absence when omitted_entries>0."),
        schema({QStringLiteral("tab_id"), QStringLiteral("job_id"), QStringLiteral("offset")},
               {{QStringLiteral("tab_id"), tab},
                {QStringLiteral("job_id"), stringProperty(QStringLiteral("Completed file_list job ID in this tab."), 200)},
                {QStringLiteral("offset"), QJsonObject{{QStringLiteral("type"), QStringLiteral("integer")},
                                                       {QStringLiteral("minimum"), 1},
                                                       {QStringLiteral("description"), QStringLiteral("Use next_offset from the previous page.")},
                                                       {QStringLiteral("maximum"), AgentFileListing::MaxRows - 1}}}}), true));
    result.append(tool(QStringLiteral("file_stat"),
        QStringLiteral("Query metadata in an approved FTP/SFTP tab. Use '.' for the approved root. Poll file_status for the result."),
        schema({QStringLiteral("tab_id"), QStringLiteral("remote_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path}}), true));
    result.append(tool(QStringLiteral("file_mkdir"),
        QStringLiteral("Create one directory in an authorized FTP/SFTP tab. The parent must exist. Use preview first to check the resolved destination."),
        schema({QStringLiteral("tab_id"), QStringLiteral("remote_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path}, {QStringLiteral("preview"), preview}}), false));
    for (const auto &name : {QStringLiteral("file_upload"), QStringLiteral("file_download")}) {
        result.append(tool(name,
            name == QStringLiteral("file_upload")
                ? QStringLiteral("Upload one local file to an authorized FTP/SFTP tab; no shell or mouse actions. Use preview first. Existing files are not overwritten unless overwrite is explicitly true.")
                : QStringLiteral("Download one remote file from an authorized FTP/SFTP tab. Use preview first. Existing local files are not overwritten unless overwrite is explicitly true."),
            schema({QStringLiteral("tab_id"), QStringLiteral("remote_path"), QStringLiteral("local_path")},
                {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), path}, {QStringLiteral("local_path"), localFile},
                 {QStringLiteral("overwrite"), overwrite}, {QStringLiteral("preview"), preview}}), false));
    }
    result.append(tool(QStringLiteral("file_upload_tree"),
        QStringLiteral("Upload an approved local directory's contents into this FTP/SFTP tab. Use preview=true first; poll file_status with job_id and check local_path, resolved_remote_path and conflicts before applying. Cancel with file_cancel. Preserves empty folders, never deletes extras or follows symlinks, skips existing files unless overwrite=true."),
        schema({QStringLiteral("tab_id"), QStringLiteral("local_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), directory},
             {QStringLiteral("local_path"), stringProperty(QStringLiteral("Absolute local directory within the directory approved in this tab. The selected folder's contents are uploaded."))},
             {QStringLiteral("overwrite"), overwrite}, {QStringLiteral("preview"), preview}}), false));
    result.append(tool(QStringLiteral("file_download_tree"),
        QStringLiteral("Download this FTP/SFTP directory's contents into an approved local directory. Use preview=true first; poll file_status with job_id and check local_path, resolved_remote_path and conflicts before applying. Cancel with file_cancel. Preserves empty folders, never deletes extras or follows symlinks, skips existing files unless overwrite=true."),
        schema({QStringLiteral("tab_id"), QStringLiteral("local_path")},
            {{QStringLiteral("tab_id"), tab}, {QStringLiteral("remote_path"), directory},
             {QStringLiteral("local_path"), stringProperty(QStringLiteral("Absolute destination directory inside the directory approved in this tab. The selected remote directory's contents are downloaded into it."))},
             {QStringLiteral("overwrite"), overwrite}, {QStringLiteral("preview"), preview}}), false));
    for (const auto &name : {QStringLiteral("file_status"), QStringLiteral("file_cancel")}) {
        result.append(tool(name,
            name == QStringLiteral("file_status")
                ? QStringLiteral("Inspect a transfer, directory query or preview using the same tab_id and job_id. Poll while state is running; inspect the terminal result before applying changes. A partial result is not full success: inspect files_skipped_existing and errors_total.")
                : QStringLiteral("Cancel a file job in the same tab. Cancellation may leave partial remote or local data; check the destination."),
            schema({QStringLiteral("tab_id"), QStringLiteral("job_id")},
                {{QStringLiteral("tab_id"), tab}, {QStringLiteral("job_id"), stringProperty(QStringLiteral("Asynchronous job_id returned by a file tool."), 200)}}),
            name == QStringLiteral("file_status")));
    }
    const QJsonObject ptyId{{QStringLiteral("session_id"),
                              stringProperty(QStringLiteral("SSH ID from ssh_pty_start, session_open or session_list. Desktop-managed IDs are shared across clients. Headless fallback IDs are process-local."))}};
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
                {QStringLiteral("text"), stringProperty(QStringLiteral("Literal text. Append \\n to submit a shell command."))}}), false));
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
        const bool download = action == QStringLiteral("get");
        const bool upload = action == QStringLiteral("put");
        const QString summary = action == QStringLiteral("cp") ? QStringLiteral("Remote-to-remote copy using cp -a; data stays on server")
            : action == QStringLiteral("mv") ? QStringLiteral("Remote-to-remote move using mv; data stays on server")
            : action == QStringLiteral("get") ? QStringLiteral("Explicit remote-to-local SCP download; destination is LOCAL path")
            : QStringLiteral("Explicit local-to-remote SCP upload; source is LOCAL path");
        result.append(tool(QStringLiteral("sftp_") + action,
            QStringLiteral("FlpyLink: ") + summary +
            (download || upload ? QStringLiteral(". Synchronous, up to 120 seconds. Check the destination before replacing files.")
                                : QStringLiteral(". Check the remote destination before replacing files.")),
            schema({QStringLiteral("profile"), QStringLiteral("source"), QStringLiteral("destination")},
                {{QStringLiteral("profile"), profile},
                 {QStringLiteral("source"), stringProperty(upload ? QStringLiteral("LOCAL source file") : QStringLiteral("REMOTE source path"))},
                 {QStringLiteral("destination"), stringProperty(download ? QStringLiteral("LOCAL destination path") : QStringLiteral("REMOTE destination path"))},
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

QJsonObject diagnosed(const QString &message, const QString &code)
{
    auto result = resultText(message, true);
    result.insert(QStringLiteral("structuredContent"),
                  QJsonObject{{QStringLiteral("ok"), false},
                              {QStringLiteral("error"), message},
                              {QStringLiteral("reason_code"), code}});
    return result;
}

// Check the flat schemas published by tools/list before starting any desktop
// or remote operation. A misspelled preview flag must never become a write.
QJsonObject validateArguments(const QJsonArray &tools, const QString &name, const QJsonObject &args)
{
    QJsonObject input;
    for (const auto &entry : tools) {
        const auto definition = entry.toObject();
        if (definition.value(QStringLiteral("name")) == name) {
            input = definition.value(QStringLiteral("inputSchema")).toObject();
            break;
        }
    }
    if (input.isEmpty())
        return diagnosed(QStringLiteral("Unknown tool. Select a tool from tools/list."), QStringLiteral("unknown_tool"));

    // Report only published names and constraints. An unrecognized key or
    // caller-supplied value may itself contain sensitive text.
    const auto properties = input.value(QStringLiteral("properties")).toObject();
    const auto required = input.value(QStringLiteral("required")).toArray();
    for (auto it = args.constBegin(); it != args.constEnd(); ++it) {
        if (!properties.contains(it.key()))
            return diagnosed(properties.isEmpty()
                                 ? QStringLiteral("%1 takes no arguments.").arg(name)
                                 : QStringLiteral("Unexpected argument. %1 accepts only %2.")
                                       .arg(name, properties.keys().join(QStringLiteral(", "))),
                             QStringLiteral("unexpected_argument"));
    }
    for (auto it = properties.constBegin(); it != properties.constEnd(); ++it) {
        const auto key = it.key();
        const auto value = args.value(key);
        const bool mandatory = required.contains(key);
        if (value.isUndefined() && !mandatory) continue;
        const auto rule = it.value().toObject();
        const auto type = rule.value(QStringLiteral("type")).toString();
        QString expected = type;
        if (type == QStringLiteral("boolean") && value.isBool()) continue;
        if (type == QStringLiteral("string")) {
            const auto limit = rule.value(QStringLiteral("maxLength")).toInt();
            if (value.isString() && value.toString().size() >= rule.value(QStringLiteral("minLength")).toInt() &&
                (!limit || value.toString().size() <= limit)) continue;
            if (mandatory) expected = QStringLiteral("non-empty string");
            if (limit) expected += QStringLiteral(" up to %1 characters").arg(limit);
        } else if (type == QStringLiteral("integer")) {
            const int min = rule.value(QStringLiteral("minimum")).toInt();
            const int max = rule.value(QStringLiteral("maximum")).toInt();
            const int number = value.toInt(-1);
            if (number >= min && number <= max) continue;
            expected = QStringLiteral("integer from %1 to %2").arg(min).arg(max);
        }
        const auto message = QStringLiteral("%1 expects %2 (%3). %4")
                                 .arg(name, key, expected, rule.value(QStringLiteral("description")).toString());
        return diagnosed(message.trimmed(), QStringLiteral("invalid_") + key);
    }
    return {};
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
        const auto protocol = args.value(QStringLiteral("protocol")).toString().trimmed();
        const auto terms = args.value(QStringLiteral("query")).toString().simplified()
                               .split(QLatin1Char(' '), Qt::SkipEmptyParts);
        QJsonArray profiles;
        for (const RemminaProfile &profile : discoverRemminaProfiles()) {
            if (!protocol.isEmpty() && profile.protocol.compare(protocol, Qt::CaseInsensitive) != 0) continue;
            // Search only fields returned below. Private fields must never affect matches.
            if (!std::all_of(terms.cbegin(), terms.cend(), [&](const QString &term) {
                    return profile.name.contains(term, Qt::CaseInsensitive) ||
                           profile.group.contains(term, Qt::CaseInsensitive) ||
                           profile.protocol.contains(term, Qt::CaseInsensitive);
                })) continue;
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
    const QJsonArray tools = toolDefinitions();
    McpOperations remoteOperations;
    QSocketNotifier notifier;
    QByteArray pending;
    QHash<QString, qint64> sessionReadOffsets;

    QJsonObject callTool(const QString &name, const QJsonObject &args)
    {
        if (name == QStringLiteral("session_open") || name == QStringLiteral("session_open_status")) {
            const bool poll = name == QStringLiteral("session_open_status");
            const auto selector = args.value(poll ? QStringLiteral("request_id") : QStringLiteral("profile")).toString().trimmed();
            if (selector.isEmpty() || selector.contains(QChar::Null))
                return poll ? diagnosed(QStringLiteral("Use the request_id from session_open."), QStringLiteral("invalid_request_id"))
                            : diagnosed(QStringLiteral("Choose a saved profile from profile_list."), QStringLiteral("invalid_profile"));
            if (poll ? !desktopHostPresent() : !ensureDesktopHost())
                return diagnosed(QDBusConnection::sessionBus().isConnected()
                                     ? QStringLiteral("Cannot reach FlpyLink. Start it in this user's graphical session.")
                                     : QStringLiteral("The desktop D-Bus session is unavailable. Reconnect MCP as the same desktop user with access to the user bus."),
                                 QStringLiteral("desktop_unavailable"));
            QDBusInterface gui(QStringLiteral("org.remmina.RemminaQt"), QStringLiteral("/RemminaQt"),
                               QStringLiteral("org.remmina.RemminaQt"), QDBusConnection::sessionBus());
            // Opening and displaying a tab must be one operation in the desktop
            // host. Never retry a timed-out call or fall back to a hidden PTY.
            gui.setTimeout(15000);
            const QDBusReply<QString> reply = gui.call(poll ? QStringLiteral("agentSessionOpenStatus")
                                                           : QStringLiteral("agentSessionOpen"), selector);
            if (!reply.isValid()) {
                if (reply.error().type() == QDBusError::UnknownMethod)
                    return diagnosed(QStringLiteral("Reopen FlpyLink with the same version as the MCP helper."),
                                     QStringLiteral("session_open_unavailable"));
                return diagnosed(QStringLiteral("No response from the desktop. Check tab_list before retrying."),
                                 QStringLiteral("desktop_unreachable"));
            }
            const auto data = QJsonDocument::fromJson(reply.value().toUtf8()).object();
            const bool pending = data.value(QStringLiteral("state")) == QStringLiteral("awaiting_confirmation") &&
                                 !data.value(QStringLiteral("request_id")).toString().isEmpty();
            if (!data.value(QStringLiteral("ok")).toBool() ||
                (!pending && data.value(QStringLiteral("tab_id")).toString().isEmpty()))
                return diagnosed(data.value(QStringLiteral("error")).toString(QStringLiteral("Could not verify session creation. Check tab_list.")),
                                 data.value(QStringLiteral("reason_code")).toString(QStringLiteral("session_open_failed")));
            auto result = resultText(reply.value());
            result.insert(QStringLiteral("structuredContent"), data);
            return result;
        }
        if (name == QStringLiteral("tab_list") || name.startsWith(QStringLiteral("file_"))) {
            const bool listingTabs = name == QStringLiteral("tab_list");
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
            auto clean = args;
            const auto tabId = clean.take(QStringLiteral("tab_id")).toString();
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
                       {QStringLiteral("instructions"), QStringLiteral(
                           "FlpyLink is a Qt remote workspace. MCP is its sole AI bridge. Use tools/list for arguments. "
                           "Only run authorized commands and file changes. Never send credentials. Saved credentials stay in the wallet.\n"
                           "Connections — Check tab_list and session_list first. Reuse existing sessions. With authorization, "
                           "find an exact name with profile_list and use session_open to show an SSH, SFTP, FTP, RDP or VNC tab. "
                           "If awaiting_confirmation, ask the user to decide in FlpyLink and poll session_open_status with request_id. "
                           "Opening a tab does not confirm login or grant file access. Only SSH returns a session_id.\n"
                           "SSH — On desktop, read session_view, type with session_send, "
                           "then submit with session_key (Enter). Respect human input ownership. "
                           "ssh_pty_start opens a shared background terminal. Close it explicitly "
                           "when done. For opted-in source=mcp-headless use ssh_pty_read, ssh_pty_write and ssh_pty_close in this client.\n"
                           "File tabs — Use tab_list to match the FTP/SFTP tab. Check file_agent_allowed, file_agent_local_allowed "
                           "and both roots. If file_session_ready=false, wait for login. Use file_* with that tab_id, relative remote paths and absolute local paths. "
                           "Use file_upload_tree or file_download_tree for directories. Preview writes with preview=true and "
                           "poll file_status using the same tab_id and job_id. Review paths and conflicts before applying.\n"
                           "Access — Reuse existing grants. Global access grants both roots (/) unless revoked. If access is off, "
                           "ask once for File → Allow AI file transfers… (文件 → 允许 AI 传输文件…) in that tab to approve both "
                           "directories. To review an existing grant, look for the current access label ending in 查看或更改… "
                           "in the File menu. Check invalid_remote_path and invalid_local_path against the roots before changing grants. "
                           "On desktop_unavailable, check the desktop user and D-Bus session. If tools are missing, check "
                           "tools/list and match GUI/helper releases.\n"
                           "Independent work — ssh_exec and sftp_* are separate bounded SSH/SCP tasks listed by activity_list. "
                           "Never use them to bypass a denied grant. sftp_cp and sftp_mv keep data on the remote host.")},
                       {QStringLiteral("serverInfo"), QJsonObject{{QStringLiteral("name"), QStringLiteral("FlpyLink")},
                                                                  {QStringLiteral("version"), QCoreApplication::applicationVersion()}}}});
        } else if (method == QStringLiteral("ping")) {
            reply(id, {});
        } else if (method == QStringLiteral("tools/list")) {
            reply(id, {{QStringLiteral("tools"), tools}});
        } else if (method == QStringLiteral("tools/call")) {
            const QString name = params.value(QStringLiteral("name")).toString();
            const auto arguments = params.value(QStringLiteral("arguments"));
            if (name.isEmpty() || (!arguments.isUndefined() && !arguments.isObject())) {
                error(id, -32602, QStringLiteral("tools/call expects a tool name and an optional arguments object."));
                return;
            }
            const auto args = arguments.toObject();
            const auto failure = validateArguments(tools, name, args);
            reply(id, failure.isEmpty() ? callTool(name, args) : failure);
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
    McpDesktop::prepare();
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
