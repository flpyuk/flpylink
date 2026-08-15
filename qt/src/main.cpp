#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>
#include <QMetaObject>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Remmina Qt"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.5.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("Remmina"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.remmina.RemminaQt"));
    if (QIcon::themeName().isEmpty())
        QIcon::setThemeName(QStringLiteral("breeze"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("org.remmina.Remmina"),
                                       QIcon::fromTheme(QStringLiteral("computer"))));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Experimental Qt 6 shell for Remmina"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption backendOption({QStringLiteral("b"), QStringLiteral("backend")},
                                     QStringLiteral("Remmina backend executable"),
                                     QStringLiteral("path"));
    parser.addOption(backendOption);
    QCommandLineOption newOption(QStringLiteral("new"),
                                 QStringLiteral("Open the Qt profile editor"));
    parser.addOption(newOption);
    QCommandLineOption sftpOption(QStringLiteral("sftp"),
                                  QStringLiteral("Open the KIO SFTP browser for a profile"),
                                  QStringLiteral("profile"));
    parser.addOption(sftpOption);
    QCommandLineOption preferencesOption(QStringLiteral("preferences"),
                                         QStringLiteral("Open the Qt preferences dialog"));
    parser.addOption(preferencesOption);
    parser.process(app);

    QString backend = parser.value(backendOption);
    if (backend.isEmpty())
        backend = qEnvironmentVariable("REMMINA_BACKEND", "remmina");

    MainWindow window(backend);
    window.show();
    if (parser.isSet(newOption))
        QMetaObject::invokeMethod(&window, "createProfile", Qt::QueuedConnection);
    if (parser.isSet(sftpOption)) {
        const QString path = parser.value(sftpOption);
        QTimer::singleShot(0, &window, [&window, path] { window.openSftpProfilePath(path); });
    }
    if (parser.isSet(preferencesOption))
        QMetaObject::invokeMethod(&window, "showPreferences", Qt::QueuedConnection);
    return app.exec();
}
