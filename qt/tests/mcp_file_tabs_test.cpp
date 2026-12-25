// Real 'flpylink mcp' stdio path, with a stub desktop on a private D-Bus.
// No user profiles, network operations or graphical session are involved.
#include <QCoreApplication>
#include <QDBusConnection>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>

static QString json(const QJsonObject &value)
{
    return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact));
}

class FileTabs : public QObject {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.remmina.RemminaQt")
public:
    QString root = "/first";
    bool legacy = true;
    int operations = 0;

public slots:
    QStringList agentTabList() const
    {
        const bool allowed = !root.isEmpty();
        QJsonObject row{{"tab_id", "site"}, {"file_agent_allowed", allowed}, {"file_agent_local_allowed", allowed}};
        if (allowed) {
            row.insert("file_agent_remote_root", root);
            row.insert("file_agent_local_root", "/local" + root);
        }
        return {json(row), json({{"tab_id", "other"}, {"file_agent_allowed", false}, {"file_agent_local_allowed", false}})};
    }

    QString agentFileTabOperation(const QString &tab, const QString &op, const QString &arguments)
    {
        ++operations;
        if (tab != "site" || root.isEmpty())
            return json({{"ok", false}, {"reason_code", "file_access_off"}, {"error", "Permission required"}});
        if (legacy)
            return json({{"ok", false}, {"error", "Unknown file operation."}});
        const auto args = QJsonDocument::fromJson(arguments.toUtf8()).object();
        if (op == "file_list" && args.value("page_size").toInt() == 73 && args.value("remote_path") == "assets")
            return json({{"ok", true}, {"job_id", "listing"}, {"state", "running"}});
        if (op == "file_list_page" && args.value("job_id") == "listing" && args.value("offset").toInt() == 73)
            return json({{"ok", true}, {"job_id", "listing"}, {"state", "completed"}, {"has_more", false},
                         {"entries", QJsonArray{QJsonObject{{"name", "last.html"}}}}});
        if (op == "file_upload_tree" && args.value("preview").toBool() && args.value("remote_path") == "." &&
            args.value("local_path") == "/local/first/static" && !args.contains("overwrite"))
            return json({{"ok", true}, {"job_id", "plan"}, {"state", "running"}});
        if (op == "file_status" && args.value("job_id") == "plan" && root == "/first")
            return json({{"ok", true}, {"job_id", "plan"}, {"state", "completed"}, {"preview", true},
                         {"resolved_remote_path", root}, {"local_path", "/local/first/static"}});
        return json({{"ok", false}, {"error", "Unexpected operation"}});
    }
};

// Wait in a Qt event loop so the stub can answer D-Bus calls from the child.
static QJsonObject rpc(QProcess &client, const QString &method, const QJsonObject &params)
{
    static int sequence = 0;
    const QJsonObject request{{"jsonrpc", "2.0"}, {"id", ++sequence}, {"method", method}, {"params", params}};
    QEventLoop loop;
    QObject::connect(&client, &QProcess::readyReadStandardOutput, &loop, [&] {
        if (client.canReadLine()) loop.quit();
    });
    QObject::connect(&client, &QProcess::finished, &loop, &QEventLoop::quit);
    QTimer::singleShot(4000, &loop, &QEventLoop::quit);
    client.write(json(request).toUtf8() + '\n');
    loop.exec();
    const auto response = QJsonDocument::fromJson(client.readLine()).object();
    if (response.value("id").toInt() != sequence) return {};
    return response.value("result").toObject();
}

static QJsonObject call(QProcess &client, const QString &name, const QJsonObject &args = {})
{
    const auto result = rpc(client, "tools/call", {{"name", name}, {"arguments", args}});
    const auto data = result.value("structuredContent").toObject();
    const auto text = result.value("content").toArray().at(0).toObject().value("text").toString();
    const auto legacy = QJsonDocument::fromJson(text.toUtf8());
    if (data.isEmpty() || result.value("isError").toBool() != !data.value("ok").toBool(true))
        return {};
    if (name == "tab_list")
        return legacy.isArray() && legacy.array() == data.value("tabs").toArray() ? data : QJsonObject{};
    if (legacy.isObject() ? legacy.object() != data : text != data.value("error").toString()) return {};
    return data;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir home;
    if (argc != 3 || app.arguments().at(1) != "--isolated-session" || !home.isValid()) return 1;
    auto bus = QDBusConnection::sessionBus();
    FileTabs gui;
    if (!bus.registerService("org.remmina.RemminaQt") ||
        !bus.registerObject("/RemminaQt", &gui, QDBusConnection::ExportAllSlots)) return 2;

    QProcess client;
    auto env = QProcessEnvironment::systemEnvironment();
    for (const auto &key : {"HOME", "XDG_DATA_HOME", "XDG_CONFIG_HOME", "XDG_CACHE_HOME"})
        env.insert(key, home.path());
    client.setProcessEnvironment(env);
    client.start(app.arguments().at(2), {"mcp"});
    if (!client.waitForStarted(3000)) return 3;
    const auto hello = rpc(client, "initialize", {{"protocolVersion", "2025-06-18"}, {"capabilities", QJsonObject{}},
                                                   {"clientInfo", QJsonObject{{"name", "tab-test"}, {"version", "1"}}}});
    if (hello.value("protocolVersion") != "2025-06-18") return 13;
    client.write(json({{"jsonrpc", "2.0"}, {"method", "notifications/initialized"}}).toUtf8() + '\n');
    const auto tabsMatch = [&] {
        const auto tabs = call(client, "tab_list").value("tabs").toArray();
        const auto expected = gui.agentTabList();
        if (tabs.size() != expected.size()) return false;
        for (int i = 0; i < tabs.size(); ++i)
            if (tabs.at(i).toObject() != QJsonDocument::fromJson(expected.at(i).toUtf8()).object()) return false;
        return true;
    };
    if (!tabsMatch()) return 4;
    // Older desktops must not fall back to an interactive connectProfilePath
    // or a background terminal when the new session API is missing.
    if (call(client, "session_open", {{"profile", "example"}}).value("reason_code") != "session_open_unavailable")
        return 21;
    QJsonObject tree{{"tab_id", "site"}, {"preview", true}, {"local_path", "/local/first/static"}, {"remote_path", "."}};
    for (const auto &op : {"file_upload_tree", "file_download_tree"})
        if (call(client, op, tree).value("reason_code") != "file_tab_operation_unavailable") return 5;
    gui.legacy = false;
    tree.insert("tab_id", "other");
    if (call(client, "file_upload_tree", tree).value("reason_code") != "file_access_off") return 6;
    tree.insert("tab_id", "site");
    tree.insert("remote_path", QJsonValue::Null);
    if (call(client, "file_upload_tree", tree).value("reason_code") != "invalid_remote_path" || gui.operations != 3)
        return 7;
    tree.insert("remote_path", ".");
    auto invalidLocal = tree;
    invalidLocal.insert("local_path", false);
    if (call(client, "file_download_tree", invalidLocal).value("reason_code") != "invalid_local_path" || gui.operations != 3)
        return 14;
    const auto start = call(client, "file_upload_tree", tree);
    if (start.value("state") != "running" || start.value("job_id") != "plan") return 8;
    const QJsonObject poll{{"tab_id", "site"}, {"job_id", start.value("job_id")}};
    const auto plan = call(client, "file_status", poll);
    if (plan.value("state") != "completed" || !plan.value("preview").toBool() ||
        plan.value("resolved_remote_path") != gui.root || plan.value("local_path") != tree.value("local_path")) return 9;

    QJsonObject listing{{"tab_id", "site"}, {"remote_path", "assets"}, {"page_size", 73}};
    QJsonObject next{{"tab_id", "site"}, {"job_id", "listing"}, {"offset", 73}};
    const int before = gui.operations;
    for (const auto &bad : QJsonArray{0, -1, 251, "1", false, 1.5, QJsonValue::Null}) {
        auto wrong = listing;
        wrong.insert("page_size", bad);
        if (call(client, "file_list", wrong).value("reason_code") != "invalid_page_size") return 15;
    }
    for (const auto &bad : QJsonArray{0, -1, 8192, "73", true, 1.5, QJsonValue::Null}) {
        auto wrong = next;
        wrong.insert("offset", bad);
        if (call(client, "file_list_page", wrong).value("reason_code") != "invalid_offset") return 16;
    }
    if (gui.operations != before || call(client, "file_list", listing).value("job_id") != "listing") return 17;
    if (call(client, "file_list_page", next).value("entries").toArray().at(0).toObject().value("name") != "last.html")
        return 18;
    gui.legacy = true;
    if (call(client, "file_list_page", next).value("reason_code") != "file_tab_operation_unavailable") return 19;
    gui.legacy = false;
    // Same tab ID and same MCP process throughout: never cache or restore old grants.
    gui.root.clear();
    if (call(client, "file_list_page", next).value("reason_code") != "file_access_off") return 20;
    if (!tabsMatch() || call(client, "file_status", poll).value("reason_code") != "file_access_off") return 10;
    gui.root = "/replacement";
    if (!tabsMatch()) return 11;
    client.closeWriteChannel();
    return client.waitForFinished(3000) && client.exitStatus() == QProcess::NormalExit && !client.exitCode() ? 0 : 12;
}

#include "mcp_file_tabs_test.moc"
