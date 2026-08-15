#include <KIO/CopyJob>
#include <KIO/ListJob>
#include <KIO/UDSEntry>
#include <KJob>

#include <QCoreApplication>
#include <QEventLoop>
#include <QDir>
#include <QFile>
#include <QTemporaryDir>
#include <QUrl>

static bool runJob(KJob *job)
{
    QEventLoop loop;
    bool ok = false;
    QObject::connect(job, &KJob::result, &loop, [&](KJob *finished) {
        ok = finished->error() == 0;
        loop.quit();
    });
    loop.exec();
    return ok;
}

int main(int argc, char **argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir temp;
    if (!temp.isValid())
        return 1;

    const QString source = temp.filePath(QStringLiteral("source.txt"));
    QFile file(source);
    if (!file.open(QIODevice::WriteOnly) || file.write("kio-smoke\n") < 0)
        return 2;
    file.close();    const QString destination = temp.filePath(QStringLiteral("dest"));
    if (!QDir().mkpath(destination))
        return 3;

    auto *copyJob = KIO::copy(QUrl::fromLocalFile(source),
                              QUrl::fromLocalFile(destination),
                              KIO::HideProgressInfo);
    if (!runJob(copyJob))
        return 4;
    if (!QFile::exists(QDir(destination).filePath(QStringLiteral("source.txt"))))
        return 5;

    QStringList names;
    auto *listJob = KIO::listDir(
        QUrl::fromLocalFile(destination), KIO::HideProgressInfo,
        KIO::ListJob::ListFlag::ExcludeDotAndDotDot);
    QObject::connect(listJob, &KIO::ListJob::entries,
                     &app, [&](KIO::Job *, const KIO::UDSEntryList &entries) {
        for (const auto &entry : entries)
            names.append(entry.stringValue(KIO::UDSEntry::UDS_NAME));
    });
    if (!runJob(listJob))
        return 6;
    if (!names.contains(QStringLiteral("source.txt")))
        return 7;

    return 0;
}