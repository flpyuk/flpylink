// Local stdio MCP adapter for the existing Remmina Qt profile and GUI-session APIs.
// No listening socket and no credential-lookup tool: the invoking agent inherits
// only the privileges of the desktop user who explicitly launches this process.
#include "profileconnection.h"

#include <QCoreApplication>
#include <QDBusConnection>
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
    const auto id = stringProperty(QStringLiteral("Ephemeral ID from session_list; rediscover after restarting the GUI."));
    return {
        tool(QStringLiteral("session_list"),
             QStringLiteral("List live SSH GUI tabs. These are existing QTermWidget sessions, not new SSH connections."),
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
}

QJsonObject resultText(const QString &value, bool error = false)
{
    return {{QStringLiteral("content"),
             QJsonArray{QJsonObject{{QStringLiteral("type"), QStringLiteral("text")},
                                    {QStringLiteral("text"), value}}}},
            {QStringLiteral("isError"), error}};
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
        name != QStringLiteral("session_key"))
        return resultText(QStringLiteral("unknown tool"), true);

    QDBusInterface gui(QStringLiteral("org.remmina.RemminaQt"),
                       QStringLiteral("/RemminaQt"), QStringLiteral("org.remmina.RemminaQt"),
                       QDBusConnection::sessionBus());
    if (!gui.isValid())
        return resultText(QStringLiteral("Remmina Qt GUI is not running on this user's session bus"), true);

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
                                        {QStringLiteral("state"), fields.mid(3).join(QStringLiteral("\t"))}});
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
                             : resultText(QStringLiteral("Session closed"), true);
    }
    const QString key = args.value(QStringLiteral("key")).toString();
    if (key.isEmpty()) return resultText(QStringLiteral("key is required"), true);
    const QDBusReply<bool> reply = gui.call(QStringLiteral("agentSessionKey"), id, key);
    return !reply.isValid() ? resultText(reply.error().message(), true)
         : reply.value() ? resultText(QStringLiteral("Key sent"))
                         : resultText(QStringLiteral("Session closed or unsupported key"), true);
}

class McpServer final : public QObject {
public:
    explicit McpServer(QObject *parent = nullptr) : QObject(parent), notifier(STDIN_FILENO, QSocketNotifier::Read, this)
    {
        connect(&notifier, &QSocketNotifier::activated, this, [this] { readInput(); });
    }

private:
    QSocketNotifier notifier;
    QByteArray pending;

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
                       {QStringLiteral("serverInfo"), QJsonObject{{QStringLiteral("name"), QStringLiteral("remmina-qt-mcp")},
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
            reply(id, runTool(name, params.value(QStringLiteral("arguments")).toObject()));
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
    app.setApplicationName(QStringLiteral("remmina-qt-mcp"));
#ifdef REMMINA_QT_VERSION
    app.setApplicationVersion(QStringLiteral(REMMINA_QT_VERSION));
#else
    app.setApplicationVersion(QStringLiteral("0.18.0"));
#endif
    McpServer server;
    return app.exec();
}
