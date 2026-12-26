#include "privateagent.h"
#include "profiledocument.h"
#include "sftpsessionpage.h"
#include <QApplication>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDBusConnection>
#include <QDialog>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLineEdit>
#include <QDialogButtonBox>
#include <QPushButton>
#include <QProcess>
#include <QTableView>
#include <QTimer>
#include <cstdio>

class IsolatedWallet : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.kde.KWallet")
public slots:
    QString localWallet() { return QStringLiteral("loopback-test-only"); }
    int open(const QString &, qlonglong, const QString &) { return 81; }
    int close(int, bool, const QString &) { return 0; }
    bool hasFolder(int, const QString &, const QString &) { return m_folder; }
    bool createFolder(int, const QString &, const QString &) { return m_folder = true; }
    bool hasEntry(int, const QString &, const QString &key, const QString &) { return entries.contains(key); }
    QString readPassword(int, const QString &, const QString &key, const QString &) { return entries.value(key); }
    int writePassword(int, const QString &, const QString &key, const QString &value, const QString &)
    { entries.insert(key, value); return 0; }
    int removeEntry(int, const QString &, const QString &key, const QString &) { entries.remove(key); return 0; }
public:
    QHash<QString, QString> entries;
private:
    bool m_folder = false;
};

static const QString fixtureSecret = QStringLiteral("fixture-only-not-a-real-secret");

static int guiRun(int argc, char **argv)
{
    QApplication app(argc, argv);
    const QString file = QFileInfo(QString::fromLocal8Bit(argv[2])).absoluteFilePath();
    const QString mode = QString::fromLocal8Bit(argv[3]);
    const int expected = mode.startsWith("agent-hit") ||
                         mode == QStringLiteral("reuse") || mode == QStringLiteral("wrong-host") ||
                         mode == QStringLiteral("pick-cancel") ? 0 :
                         mode == QStringLiteral("wrong-then-remember") ? 2 : 1;
    ProfileDocument doc;
    if (!doc.load(file)) return 3;
    RemminaProfile p;
    p.filePath = file;
    p.name = doc.value(QStringLiteral("name"));
    p.server = doc.value(QStringLiteral("server"));
    p.username = doc.value(QStringLiteral("username"));
    p.protocol = QStringLiteral("SFTP");
    p.sshAuth = 1;
    p.sshPrivateKey = doc.value(QStringLiteral("ssh_privatekey"));
    PrivateAgent agent;
    if (!agent.start()) return 4;
    if (mode.startsWith("agent-")) {
        // Simulate AddKeysToAgent after terminal login. Only the test's
        // application-private agent is populated, never the wallet.
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert("SSH_ASKPASS", qEnvironmentVariable("HOME") + "/fixture-askpass");
        env.insert("SSH_ASKPASS_REQUIRE", "force");
        QProcess add;
        add.setProcessEnvironment(env);
        add.setStandardInputFile(QProcess::nullDevice());
        add.start("ssh-add", {"-q", mode.startsWith("agent-hit") ? p.sshPrivateKey
                                   : qEnvironmentVariable("HOME") + "/.ssh/native-deploy"});
        if (!add.waitForFinished(4000) || add.exitCode() != 0) return 23;
    }
    SftpSessionPage page(p, nullptr, mode == "agent-hit-auto");
    page.show();
    int prompts = 0;
    int picks = 0;
    const bool expectPick = mode.startsWith(QStringLiteral("pick-"));
    bool listed = false;
    bool refused = false;
    QTimer driver;
    driver.setInterval(20);
    QObject::connect(&driver, &QTimer::timeout, &app, [&] {
        for (auto *w : QApplication::topLevelWidgets()) {
            auto *dialog = qobject_cast<QDialog *>(w);
            if (!dialog || dialog->property("fixtureHandled").toBool()) continue;
            if (dialog->objectName() == QStringLiteral("flpylinkSftpKeyChoice")) {
                dialog->setProperty("fixtureHandled", true);
                ++picks;
                if (mode == QStringLiteral("pick-cancel") || !expectPick) {
                    dialog->reject();
                    continue;
                }
                auto *path = dialog->findChild<QLineEdit *>(QStringLiteral("sftpPrivateKeyPath"));
                auto *save = dialog->findChild<QCheckBox *>(QStringLiteral("saveSftpPrivateKeyPath"));
                auto *buttons = dialog->findChild<QDialogButtonBox *>();
                if (!path || !save || !save->isEnabled() || !save->isChecked() || !buttons) {
                    app.exit(5);
                    return;
                }
                path->setText(qEnvironmentVariable("HOME") + QStringLiteral("/.ssh/native-deploy"));
                buttons->button(QDialogButtonBox::Ok)->click();
                continue;
            }
            if (dialog->objectName() != QStringLiteral("flpylinkSftpKeyUnlock")) continue;
            dialog->setProperty("fixtureHandled", true);
            auto *secret = dialog->findChild<QLineEdit *>(QStringLiteral("sshSecretInput"));
            auto *remember = dialog->findChild<QCheckBox *>(QStringLiteral("rememberKeyPassphrase"));
            if (!secret || !remember || !remember->isEnabled()) { app.exit(5); return; }
            ++prompts;
            if (mode.endsWith(QStringLiteral("cancel")) || prompts > expected) {
                dialog->reject();
                continue;
            }
            remember->setChecked(mode != QStringLiteral("once"));
            secret->setText(mode == QStringLiteral("wrong-then-remember") && prompts == 1
                            ? QStringLiteral("wrong-fixture-value") : fixtureSecret);
            dialog->accept();
        }
    });
    QObject::connect(&page, &SftpSessionPage::statusChanged, &app, [&](const QString &status) {
        auto *table = page.findChild<QTableView *>();
        if (table && table->model() && status.contains(QStringLiteral("个项目"))) {
            for (int i = 0; i < table->model()->rowCount(); ++i)
                if (table->model()->index(i, 0).data().toString() == QStringLiteral("sftp-regression-folder"))
                    listed = true;
        }
        refused = refused || status.contains(QStringLiteral("私钥未解锁")) ||
                  status.contains(QStringLiteral("尚未选择 SFTP 私钥"));
        if (listed || refused) QTimer::singleShot(300, &app, &QCoreApplication::quit);
    });
    driver.start();
    QTimer::singleShot(mode == QStringLiteral("wrong-host") ? 4500 : 12000, &app, &QCoreApplication::quit);
    const int appStatus = app.exec();
    const bool success = mode.endsWith(QStringLiteral("cancel")) ? refused && !listed :
                         mode == QStringLiteral("wrong-host") ? !listed : listed;
    if (appStatus || !success || prompts != expected || picks != int(expectPick)) {
        std::fprintf(stderr, "SFTP GUI fixture check failed: status=%d listed=%d refused=%d prompts=%d expected=%d picks=%d\n",
                     appStatus, int(listed), int(refused), prompts, expected, picks);
        return 6;
    }
    return 0;
}

static int controller(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    IsolatedWallet wallet;
    auto bus = QDBusConnection::sessionBus();
    if (!bus.registerService(QStringLiteral("org.kde.kwalletd6")) ||
        !bus.registerObject(QStringLiteral("/modules/kwalletd6"), &wallet, QDBusConnection::ExportAllSlots))
        return 7;
    const QString profile = QString::fromLocal8Bit(argv[1]);
    const QString otherProfile = QString::fromLocal8Bit(argv[2]);
    const QString unspecified = QString::fromLocal8Bit(argv[3]);
    auto run = [&](const QString &path, const QString &mode) {
        QProcess child;
        auto env = QProcessEnvironment::systemEnvironment();
        env.insert(QStringLiteral("REMMINA_CREDENTIAL_BACKEND"), QStringLiteral("kwallet"));
        env.remove(QStringLiteral("SSH_AUTH_SOCK"));
        child.setProcessEnvironment(env);
        QEventLoop loop;
        QTimer timer;
        timer.setSingleShot(true);
        QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
        QObject::connect(&child, &QProcess::finished, &loop, &QEventLoop::quit);
        QObject::connect(&child, &QProcess::errorOccurred, &loop, &QEventLoop::quit);
        child.start(QCoreApplication::applicationFilePath(), {QStringLiteral("--gui"), path, mode});
        timer.start(15000);
        loop.exec();
        if (child.state() != QProcess::NotRunning) {
            child.kill();
            child.waitForFinished();
        }
        if (child.exitStatus() != QProcess::NormalExit || child.exitCode() != 0) {
            std::fprintf(stderr, "SFTP child %s failed: %s\n", qPrintable(mode),
                         child.readAllStandardError().constData());
            return false;
        }
        return true;
    };
    // A stale adjacent .pub must neither suppress the expected prompt for
    // the wrong key nor cause a redundant prompt for the right one.
    const auto base = qEnvironmentVariable("HOME") + "/.ssh/";
    const auto pub = base + "id_ed25519.pub";
    if (!QFile::rename(pub, pub + ".orig") || !QFile::copy(base + "native-deploy.pub", pub)) return 24;
    if (!run(profile, "agent-hit") || !run(profile, "agent-miss-cancel") ||
        !wallet.entries.isEmpty()) return 25;
    if (!QFile::remove(pub) || !run(profile, "agent-hit-auto") || !wallet.entries.isEmpty() ||
        !QFile::rename(pub + ".orig", pub)) return 26;
    if (!run(profile, QStringLiteral("cancel")) || !wallet.entries.isEmpty()) return 8;
    if (!run(profile, QStringLiteral("once")) || !wallet.entries.isEmpty()) return 9;
    if (!run(profile, QStringLiteral("wrong-then-remember")) || wallet.entries.size() != 1 ||
        wallet.entries.constBegin().value() != fixtureSecret ||
        !wallet.entries.constBegin().key().startsWith(QStringLiteral("ssh_passphrase:"))) return 10;
    if (!run(profile, QStringLiteral("reuse")) || wallet.entries.size() != 1) return 11;
    if (!run(otherProfile, QStringLiteral("cancel")) || wallet.entries.size() != 1) return 12;
    auto readProfileBytes = [&] {
        QFile file(unspecified);
        return file.open(QIODevice::ReadOnly) ? file.readAll() : QByteArray{};
    };
    const auto original = readProfileBytes();
    if (original.isEmpty() || !run(unspecified, QStringLiteral("pick-cancel")) ||
        readProfileBytes() != original || wallet.entries.size() != 1) return 18;
    if (!run(unspecified, QStringLiteral("pick-unlock-cancel")) ||
        readProfileBytes() != original || wallet.entries.size() != 1) return 19;
    if (!run(unspecified, QStringLiteral("pick-remember")) || wallet.entries.size() != 2) return 20;
    const auto expectedPath = qEnvironmentVariable("HOME").toUtf8() + QByteArrayLiteral("/.ssh/native-deploy");
    if (!readProfileBytes().contains("ssh_privatekey=" + expectedPath + '\n') ||
        readProfileBytes().contains(fixtureSecret.toUtf8())) return 21;
    if (!run(unspecified, QStringLiteral("reuse")) || wallet.entries.size() != 2) return 22;

    // Changing only known_hosts must never lead to a successful listing,
    // even though the saved fixture passphrase can unlock the same key.
    const QString sshDir = qEnvironmentVariable("HOME") + QStringLiteral("/.ssh/");
    QFile known(sshDir + QStringLiteral("known_hosts"));
    QFile alternate(sshDir + QStringLiteral("other.pub"));
    if (!known.open(QIODevice::ReadWrite) || !alternate.open(QIODevice::ReadOnly)) return 13;
    const auto host = known.readAll().split(' ').constFirst();
    auto fields = alternate.readAll().simplified().split(' ');
    if (fields.size() < 2 || !known.resize(0) || !known.seek(0)) return 14;
    known.write(host + ' ' + fields[0] + ' ' + fields[1] + '\n');
    known.close();
    if (!run(profile, QStringLiteral("wrong-host"))) return 15;
    if (!QFile::remove(sshDir + QStringLiteral("id_ed25519")) ||
        !QFile::copy(sshDir + QStringLiteral("other"), sshDir + QStringLiteral("id_ed25519"))) return 16;
    // The same profile but new key bytes must have no cached phrase, so
    // we see a fresh local dialog and cancel before initiating SSH.
    if (!run(profile, QStringLiteral("cancel")) || wallet.entries.size() != 2) return 17;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc == 4 && QByteArray(argv[1]) == QByteArrayLiteral("--gui")) return guiRun(argc, argv);
    if (argc == 4) return controller(argc, argv);
    return 1;
}
#include "sftp_passphrase_loopback_test.moc"
