#include "profiledocument.h"

#include <KIO/ListJob>
#include <KIO/UDSEntry>
#include <KJob>

#include <QCoreApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QProcess>
#include <QProcessEnvironment>
#include <QTimer>
#include <QUrl>

#include <cstdio>

static void splitServer(const QString &server, QString *host, int *port)
{
    *host = server.trimmed();
    *port = -1;
    const int colon = host->lastIndexOf(':');
    bool ok = false;
    const int parsed = colon > 0 ? host->mid(colon + 1).toInt(&ok) : -1;
    if (ok && host->count(':') == 1) {
        *host = host->left(colon);
        *port = parsed;
    }
}

static QByteArray lookupPassword(const QString &helper, const QString &profile)
{
    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), profile);
    env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QStringLiteral("password"));
    process.setProcessEnvironment(env);
    process.start(helper, {QStringLiteral("--lookup")});
    if (!process.waitForStarted(3000)) return {};
    if (!process.waitForFinished(5000) || process.exitCode() != 0) return {};
    return process.readAllStandardOutput();
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    if (argc != 3) return 2;
    const QString profilePath = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
    const QString helper = QFileInfo(QString::fromLocal8Bit(argv[2])).absoluteFilePath();

    ProfileDocument document;
    QString error;
    if (!document.load(profilePath, &error)) return 3;
    const QByteArray password = lookupPassword(helper, profilePath);
    if (password.isEmpty()) return 4;

    QString host;
    int port = -1;
    splitServer(document.value(QStringLiteral("server")), &host, &port);
    QUrl url;
    url.setScheme(QStringLiteral("sftp"));
    url.setHost(host);
    url.setUserName(document.value(QStringLiteral("username")));
    url.setPassword(QString::fromUtf8(password));
    if (port > 0) url.setPort(port);
    url.setPath(QStringLiteral("/"));

    int entryCount = 0;
    auto *job = KIO::listDir(url, KIO::HideProgressInfo,
                             KIO::ListJob::ListFlag::ExcludeDotAndDotDot);
    QObject::connect(job, &KIO::ListJob::entries, &app,
                     [&](KIO::Job *, const KIO::UDSEntryList &entries) {
        entryCount += entries.size();
    });
    QEventLoop loop;
    bool finished = false;
    QTimer timer;
    timer.setSingleShot(true);
    timer.start(15000);
    QObject::connect(&timer, &QTimer::timeout, &loop, &QEventLoop::quit);
    QObject::connect(job, &KJob::result, &loop, [&](KJob *) {
        finished = true;
        loop.quit();
    });
    loop.exec();
    if (!finished) return 5;
    if (job->error()) return 6;
    std::printf("sftp-auth-entries=%d\n", entryCount);
    return 0;
}
