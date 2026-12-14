#include "mainwindow.h"
#include "privateagent.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QDBusConnection>
#include <QDBusInterface>
#include <QFileInfo>
#include <QGuiApplication>
#include <QIcon>
#include <QMetaObject>
#include <QTimer>
#include <QTextStream>
#include <cstdio>

namespace {
constexpr auto kService = "org.remmina.RemminaQt";
constexpr auto kObjectPath = "/RemminaQt";
constexpr auto kInterface = "org.remmina.RemminaQt";
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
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
    parser.setApplicationDescription(QStringLiteral("FlpyLink — remote sessions for people and agents"));
    parser.addHelpOption();
    const QCommandLineOption versionOption({QStringLiteral("v"), QStringLiteral("version")},
        QStringLiteral("Displays version information."));
    parser.addOption(versionOption);
    QCommandLineOption backendOption({QStringLiteral("b"), QStringLiteral("backend")},
                                     QStringLiteral("Remmina backend executable"),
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
    parser.addPositionalArgument(QStringLiteral("profile"),
                                 QStringLiteral("Connect to a .remmina profile"),
                                 QStringLiteral("[profile]"));
    parser.process(app);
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
