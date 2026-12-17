#include "runtimebasename.h"
#include "mainwindow.h"
#include "privateagent.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QFileInfo>
#include <QFile>
#include <QGuiApplication>
#include <QIcon>
#include <QMetaObject>
#include <QTimer>
#if defined(Q_OS_MACOS) && defined(REMMINA_HAVE_KIO)
#include <KProtocolInfo>
#endif
#include <QTextStream>
#include <cerrno>
#include <cstdio>
#include <cstring>
#include <unistd.h>
#include "macosruntime.h"

namespace {
constexpr auto kService = "org.remmina.RemminaQt";
constexpr auto kObjectPath = "/RemminaQt";
constexpr auto kInterface = "org.remmina.RemminaQt";

int runMcp(char **argv)
{
    // Resolve the installed symlink without starting Qt or searching PATH for
    // an unrelated helper. The GUI and its headless helper are siblings.
#if defined(Q_OS_MACOS)
    const QString executable = FlpyMacRuntime::realExecutable();
#else
    const QString executable = QFileInfo(QStringLiteral("/proc/self/exe")).canonicalFilePath();
#endif
    if (executable.isEmpty()) {
        std::fputs("flpylink mcp: could not locate the running executable\n", stderr);
        return 126;
    }
    QByteArray helper = QFile::encodeName(QFileInfo(executable).absolutePath()
                                         + '/' + runtimeBaseName(executable) + QStringLiteral("-mcp"));
    // Drop the subcommand token and replace this process. File descriptors,
    // extra arguments, exit codes and signals go directly to the MCP server.
    argv[1] = helper.data();
    ::execv(helper.constData(), argv + 1);
    const int error = errno;
    std::fprintf(stderr, "flpylink mcp: could not start %s: %s\n",
                 helper.constData(), std::strerror(error));
    return error == ENOENT ? 127 : 126;
}
}

int main(int argc, char **argv)
{
    if (argc > 1 && std::strcmp(argv[1], "mcp") == 0)
        return runMcp(argv);

    QApplication app(argc, argv);
#if defined(Q_OS_MACOS)
    FlpyMacRuntime::prepare();
#endif
    // Keep the Qt settings identity: existing session, UI and wallet prefs migrate in place.
    QCoreApplication::setApplicationName(QStringLiteral("Remmina Qt"));
    QGuiApplication::setApplicationDisplayName(QStringLiteral("FlpyLink"));
    QCoreApplication::setApplicationVersion(QStringLiteral(REMMINA_QT_VERSION));
    QCoreApplication::setOrganizationName(QStringLiteral("Remmina"));
    QGuiApplication::setDesktopFileName(QStringLiteral("uk.flpy.FlpyLink"));
    if (QIcon::themeName().isEmpty())
        QIcon::setThemeName(QStringLiteral("breeze"));
    const QIcon bundledIcon(QStringLiteral(":/flpylink/flpylink.png"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("uk.flpy.FlpyLink"), bundledIcon));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("FlpyLink — remote sessions for people and agents. Start the headless MCP server with flpylink mcp."));
    parser.addHelpOption();
    const QCommandLineOption versionOption({QStringLiteral("v"), QStringLiteral("version")},
        QStringLiteral("Displays version information."));
    parser.addOption(versionOption);
    QCommandLineOption backendOption({QStringLiteral("b"), QStringLiteral("backend")},
                                     QStringLiteral("Upstream GTK Remmina backend executable"),
                                     QStringLiteral("path"));
    QCommandLineOption newOption(QStringLiteral("new"), QStringLiteral("Open the Qt profile editor"));
    QCommandLineOption sftpOption(QStringLiteral("sftp"),
                                  QStringLiteral("Open the KIO SFTP browser for a profile"),
                                  QStringLiteral("profile"));
    QCommandLineOption preferencesOption(QStringLiteral("preferences"),
                                         QStringLiteral("Open the Qt preferences dialog"));
    QCommandLineOption trayOption(QStringLiteral("tray"), QStringLiteral("Start hidden in the system tray"));
    parser.addOption(backendOption);
    parser.addOption(newOption);
    parser.addOption(sftpOption);
    parser.addOption(preferencesOption);
    parser.addOption(trayOption);
    QCommandLineOption managerOption(QStringLiteral("session-manager"), QStringLiteral("Host managed SSH sessions without showing a window"));
    parser.addOption(managerOption);
#if defined(Q_OS_MACOS) && defined(REMMINA_HAVE_KIO)
    const QCommandLineOption probeOption(QStringLiteral("verify-macos-bundle"),
        QStringLiteral("Check availability of the deployed FTP and SFTP workers"));
    parser.addOption(probeOption);
#endif
    parser.addPositionalArgument(QStringLiteral("profile"),
                                 QStringLiteral("Connect to a .remmina profile"),
                                 QStringLiteral("[profile]"));
    parser.process(app);
#if defined(Q_OS_MACOS) && defined(REMMINA_HAVE_KIO)
    if (parser.isSet(probeOption)) {
        const auto schemes = KProtocolInfo::protocols();
        const bool file = schemes.contains(QStringLiteral("file"));
        const bool ftp = schemes.contains(QStringLiteral("ftp"));
        const bool sftp = schemes.contains(QStringLiteral("sftp"));
#if defined(REMMINA_HAVE_QTERMWIDGET)
        constexpr bool ssh = true;
#else
        constexpr bool ssh = false;
#endif
        const bool bus = QDBusConnection::sessionBus().isConnected();
        QTextStream(stdout) << "bus=" << (bus ? "ready" : "missing")
                            << " ssh=" << (ssh ? "ready" : "missing")
                            << " file=" << (file ? "ready" : "missing")
                            << " ftp=" << (ftp ? "ready" : "missing")
                            << " sftp=" << (sftp ? "ready" : "missing") << Qt::endl;
        return bus && ssh && file && ftp && sftp ? 0 : 1;
    }
#endif
    if (parser.isSet(versionOption)) {
        QTextStream(stdout) << QStringLiteral("FlpyLink ") << app.applicationVersion() << Qt::endl;
        return 0;
    }

    QString backend = parser.value(backendOption);
    if (backend.isEmpty())
        backend = qEnvironmentVariable("REMMINA_BACKEND", "remmina");
    const QString positional = parser.positionalArguments().value(0);
    QDBusConnection bus = QDBusConnection::sessionBus();
    const bool ownsService = bus.registerService(QString::fromLatin1(kService));
    if (!ownsService) {
        QDBusInterface remote(QString::fromLatin1(kService), QString::fromLatin1(kObjectPath),
                              QString::fromLatin1(kInterface), bus);
        if (remote.isValid()) {
            bool requested = false;
            if (parser.isSet(newOption)) {
                remote.call(QStringLiteral("createProfile"));
                requested = true;
            }
            if (parser.isSet(preferencesOption)) {
                remote.call(QStringLiteral("showPreferences"));
                requested = true;
            }
            if (parser.isSet(sftpOption)) {
                remote.call(QStringLiteral("openSftpProfilePath"), parser.value(sftpOption));
                requested = true;
            }
            if (!positional.isEmpty()) {
                remote.call(QStringLiteral("connectProfilePath"), positional);
                requested = true;
            }
            if (!requested && !parser.isSet(trayOption) && !parser.isSet(managerOption))
                remote.call(QStringLiteral("showMainWindow"));
            return 0;
        }
    }

    if (!ownsService && parser.isSet(managerOption)) return 0;

    // Start before creating any KIO jobs, so their workers inherit our
    // per-GUI SSH_AUTH_SOCK. Previous system agent environment is preserved.
    PrivateAgent privateAgent;
    privateAgent.start();
    MainWindow window(backend);
    if (ownsService)
        bus.registerObject(QString::fromLatin1(kObjectPath), &window, QDBusConnection::ExportScriptableSlots);

    const bool hasForegroundAction = parser.isSet(newOption) || parser.isSet(sftpOption) ||
                                     parser.isSet(preferencesOption) || !positional.isEmpty();
    const bool startInTray = parser.isSet(trayOption) && !hasForegroundAction && window.trayActive();
    const bool managerOnly = parser.isSet(managerOption) && !hasForegroundAction;
    if (managerOnly) app.setQuitOnLastWindowClosed(false);
    if (!startInTray && !managerOnly)
        window.show();
    if (parser.isSet(newOption))
        QMetaObject::invokeMethod(&window, "createProfile", Qt::QueuedConnection);
    if (parser.isSet(sftpOption)) {
        const QString path = parser.value(sftpOption);
        QTimer::singleShot(0, &window, [&window, path] { window.openSftpProfilePath(path); });
    }
    if (parser.isSet(preferencesOption))
        QMetaObject::invokeMethod(&window, "showPreferences", Qt::QueuedConnection);
    if (!positional.isEmpty()) {
        const QString target = positional;
        QTimer::singleShot(0, &window, [&window, target] { window.connectProfilePath(target); });
    }
    return app.exec();
}
