#include "mainwindow.h"

#include <QApplication>
#include <QCommandLineOption>
#include <QCommandLineParser>
#include <QGuiApplication>
#include <QIcon>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QCoreApplication::setApplicationName(QStringLiteral("Remmina Qt"));
    QCoreApplication::setApplicationVersion(QStringLiteral("0.1.0"));
    QCoreApplication::setOrganizationName(QStringLiteral("Remmina"));
    QGuiApplication::setDesktopFileName(QStringLiteral("org.remmina.RemminaQt"));
    app.setWindowIcon(QIcon::fromTheme(QStringLiteral("org.remmina.Remmina")));

    QCommandLineParser parser;
    parser.setApplicationDescription(QStringLiteral("Experimental Qt 6 shell for Remmina"));
    parser.addHelpOption();
    parser.addVersionOption();
    QCommandLineOption backendOption({QStringLiteral("b"), QStringLiteral("backend")},
                                     QStringLiteral("Remmina backend executable"),
                                     QStringLiteral("path"));
    parser.addOption(backendOption);
    parser.process(app);

    QString backend = parser.value(backendOption);
    if (backend.isEmpty())
        backend = qEnvironmentVariable("REMMINA_BACKEND", "remmina");

    MainWindow window(backend);
    window.show();
    return app.exec();
}
