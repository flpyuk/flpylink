#include <QCoreApplication>
#include <QDBusConnection>
#include <QEventLoop>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocalServer>
#include <QLocalSocket>
#include <QProcess>
#include <QTemporaryDir>
#include <QTimer>
#include <cstdio>

class TestWallet : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.KWallet")
public slots:
    QString localWallet() { return QStringLiteral("temporary-test-wallet"); }
    int open(const QString &, qlonglong, const QString &) { return 1; }
    int close(int, bool, const QString &) { return 0; }
    bool hasFolder(int, const QString &, const QString &) { return folder; }
    bool createFolder(int, const QString &, const QString &) { return folder = true; }
    bool hasEntry(int, const QString &, const QString &key, const QString &) { return entries.contains(key); }
    QString readPassword(int, const QString &, const QString &key, const QString &) { return entries.value(key); }
    int writePassword(int, const QString &, const QString &key, const QString &value, const QString &)
    { entries.insert(key, value); return 0; }
    int removeEntry(int, const QString &, const QString &key, const QString &)
    { return entries.remove(key) == 1 ? 0 : -1; }
private:
    QHash<QString, QString> entries;
    bool folder = false;
};

struct Result {
    int code;
    QByteArray output;
};

static Result askpass(const QString &helper, const QString &profile, const QStringList &args,
                      const QByteArray &input = {}, const QString &bridge = {})
{
    QProcess p;
    auto env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), profile);
    env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QStringLiteral("ssh_passphrase"));
    env.insert(QStringLiteral("REMMINA_CREDENTIAL_BACKEND"), QStringLiteral("kwallet"));
    env.remove(QStringLiteral("REMMINA_QT_ASKPASS_SOCKET"));
    env.remove(QStringLiteral("REMMINA_QT_ASKPASS_TOKEN"));
    if (bridge.isEmpty()) {
        env.insert(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"), QStringLiteral("1"));
    } else {
        env.remove(QStringLiteral("REMMINA_ASKPASS_NO_PROMPT"));
        env.insert(QStringLiteral("REMMINA_QT_ASKPASS_SOCKET"), bridge);
        env.insert(QStringLiteral("REMMINA_QT_ASKPASS_TOKEN"), QStringLiteral("fixture-bridge-token"));
    }
    env.remove(QStringLiteral("DISPLAY"));
    env.remove(QStringLiteral("WAYLAND_DISPLAY"));
    env.insert(QStringLiteral("QT_QPA_PLATFORM"), QStringLiteral("invalid-test-platform"));
    p.setProcessEnvironment(env);
    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    QObject::connect(&p, &QProcess::started, &p, [&] {
        p.write(input);
        p.closeWriteChannel();
    });
    QObject::connect(&p, &QProcess::finished, &loop, &QEventLoop::quit);
    QObject::connect(&p, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    p.start(helper, args);
    timeout.start(4000);
    loop.exec();
    if (p.state() != QProcess::NotRunning) {
        p.kill();
        p.waitForFinished();
        return {-1, {}};
    }
    return {p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1, p.readAllStandardOutput()};
}

int main(int argc, char **argv)
{
    if (argc != 2) return 1;
    QCoreApplication app(argc, argv);
    QTemporaryDir directory;
    if (!directory.isValid()) return 2;
    auto bus = QDBusConnection::sessionBus();
    TestWallet wallet;
    if (!bus.registerService(QStringLiteral("org.kde.kwalletd6")) ||
        !bus.registerObject(QStringLiteral("/modules/kwalletd6"), &wallet, QDBusConnection::ExportAllSlots))
        return 3;
    const QString helper = QString::fromLocal8Bit(argv[1]);
    const QString profile = directory.filePath(QStringLiteral("fake.remmina"));
    const QString otherProfile = directory.filePath(QStringLiteral("other.remmina"));
    const QString prompt = QStringLiteral("Enter passphrase for key 'fixture':");
    const QByteArray testSecret("dummy fixture 口令 ");
    auto expect = [](bool ok, int error, const char *check) {
        if (!ok) std::fprintf(stderr, "isolated wallet check failed: %s\n", check);
        return ok ? 0 : error;
    };

    auto missing = askpass(helper, profile, {prompt});
    if (int n = expect(missing.code == 1 && missing.output.isEmpty(), 4, "no dialog on missing secret")) return n;
    auto stored = askpass(helper, profile, {QStringLiteral("--store")}, testSecret);
    if (int n = expect(stored.code == 0 && stored.output.isEmpty(), 5, "store to KWallet")) return n;
    auto reused = askpass(helper, profile, {prompt});
    if (int n = expect(reused.code == 0 && reused.output == testSecret + '\n', 6, "reuse across headless processes")) return n;
    auto checkOnly = askpass(helper, profile, {QStringLiteral("--check")});
    if (int n = expect(checkOnly.code == 0 && checkOnly.output.isEmpty(), 7, "check only does not disclose")) return n;
    auto isolated = askpass(helper, otherProfile, {prompt});
    if (int n = expect(isolated.code == 1 && isolated.output.isEmpty(), 8, "profile isolation")) return n;
    auto serverPassword = askpass(helper, profile, {QStringLiteral("alice@example.invalid's password:")});
    if (int n = expect(serverPassword.code == 1 && serverPassword.output.isEmpty(), 9, "no passphrase as server password")) return n;
    auto forgot = askpass(helper, profile, {QStringLiteral("--delete")});
    if (int n = expect(forgot.code == 0 && forgot.output.isEmpty(), 10, "forget")) return n;
    auto afterForget = askpass(helper, profile, {prompt});
    if (int n = expect(afterForget.code == 1 && afterForget.output.isEmpty(), 11, "forgotten after restart")) return n;
    QLocalServer bridge;
    bridge.setSocketOptions(QLocalServer::UserAccessOption);
    if (!bridge.listen(directory.filePath(QStringLiteral("askpass.sock")))) return 12;
    bool remember = false;
    bool accept = true;
    int requests = 0;
    QObject::connect(&bridge, &QLocalServer::newConnection, &bridge, [&] {
        auto *socket = bridge.nextPendingConnection();
        if (!socket) return;
        QObject::connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
        const auto respond = [&, socket] {
            const auto request = QJsonDocument::fromJson(socket->readAll()).object();
            if (request.value(QStringLiteral("token")).toString() != QStringLiteral("fixture-bridge-token") ||
                request.value(QStringLiteral("prompt")).toString() != prompt) {
                socket->disconnectFromServer();
                return;
            }
            ++requests;
            const QJsonObject response{
                {QStringLiteral("accepted"), accept},
                {QStringLiteral("remember"), remember},
                {QStringLiteral("value"), QString::fromLatin1(testSecret.toBase64())}
            };
            socket->write(QJsonDocument(response).toJson(QJsonDocument::Compact));
            socket->disconnectFromServer();
        };
        QObject::connect(socket, &QLocalSocket::readyRead, socket, respond);
        if (socket->bytesAvailable()) respond();
    });

    auto once = askpass(helper, profile, {prompt}, {}, bridge.fullServerName());
    if (int n = expect(once.code == 0 && once.output == testSecret + '\n', 13, "respond without remembering")) return n;
    auto afterOnce = askpass(helper, profile, {prompt});
    if (int n = expect(afterOnce.code == 1 && afterOnce.output.isEmpty(), 14, "opt-in only")) return n;
    remember = true;
    accept = false;
    auto cancelled = askpass(helper, profile, {prompt}, {}, bridge.fullServerName());
    if (int n = expect(cancelled.code == 1 && cancelled.output.isEmpty(), 15, "cancel without disclosing")) return n;
    auto afterCancel = askpass(helper, profile, {prompt});
    if (int n = expect(afterCancel.code == 1 && afterCancel.output.isEmpty(), 16, "cancel does not store")) return n;
    accept = true;
    auto remembered = askpass(helper, profile, {prompt}, {}, bridge.fullServerName());
    if (int n = expect(remembered.code == 0 && remembered.output == testSecret + '\n', 17, "remember from GUI bridge")) return n;
    auto reopened = askpass(helper, profile, {prompt});
    if (int n = expect(reopened.code == 0 && reopened.output == testSecret + '\n' && requests == 3,
                       18, "saved opt-in answer after helper restart")) return n;
    return 0;
}
#include "ssh_askpass_wallet_test.moc"
