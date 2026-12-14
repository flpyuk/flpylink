#include "sftpsessionpage.h"

#include <QApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QThread>
#include <QJsonArray>
#include <QProgressBar>
#include <QStandardItemModel>
#include <QTableView>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>

class SftpPageListingTest {
public:
    static void navigate(SftpSessionPage &page, const QUrl &url)
    {
        page.loadUrl(url, false);
    }

    static void enableFixturePassword(SftpSessionPage &page)
    {
        page.m_cachedPassword = QByteArrayLiteral("fixture-only");
        page.m_passwordLoaded = true;
    }

    // Only the fixture can inject file://; production authorization forbids it.
    static void enableFixture(SftpSessionPage &page, const QUrl &url)
    {
        page.m_agentRoot = url;
    }
};

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 1;
    if (argc == 5) {
        RemminaProfile remote;
        remote.protocol = QString::fromLocal8Bit(argv[1]);
        remote.server = QString::fromLocal8Bit(argv[2]);
        remote.username = QString::fromLocal8Bit(argv[3]);
        remote.sshAuth = 1;
        const QString root = QString::fromLocal8Bit(argv[4]);
        SftpSessionPage live(remote);
        if (remote.protocol == QStringLiteral("FTP"))
            SftpPageListingTest::enableFixturePassword(live);
        QUrl url(root);
        QElapsedTimer timer;
        QTimer::singleShot(0, &live, [&] { SftpPageListingTest::navigate(live, url); });
        timer.start();
        while (!live.agentTransferCandidate().isValid() && timer.elapsed() < 15000) {
            app.processEvents();
            QThread::msleep(10);
        }
        const auto remoteRoot = live.agentTransferCandidate();
        if (!remoteRoot.isValid()) return 40;
        QUrl other = remoteRoot;
        other.setPath(other.path() + QStringLiteral("/not-confirmed"));
        if (live.setAgentTransferScope(other, scratch.path()) ||
            live.setAgentTransferScope(remoteRoot, QStringLiteral("/")) ||
            live.setAgentTransferScope(remoteRoot, QDir::homePath()) ||
            live.agentFileAccessAllowed() || !live.agentLocalScope().isEmpty()) return 54;
        if (!live.setAgentTransferScope(remoteRoot, scratch.path()) ||
            !live.agentFileAccessAllowed() || live.agentLocalScope() != scratch.path()) return 55;
        const auto call = [&](const QString &operation, QJsonObject args) {
            const QString state = QStringLiteral("state"), job = QStringLiteral("job_id");
            auto result = live.agentFileOperation(operation, args);
            const auto id = result.value(job).toString();
            timer.restart();
            while (!id.isEmpty() && result.value(state).toString() == QStringLiteral("running") && timer.elapsed() < 8000) {
                app.processEvents();
                QThread::msleep(10);
                result = live.agentFileOperation(QStringLiteral("file_status"), {{job, id}});
            }
            qInfo() << operation << result;
            return result.value(QStringLiteral("ok")).toBool();
        };
        const QString path = QStringLiteral("remote_path"), local = QStringLiteral("local_path");
        const QString src = scratch.filePath(QStringLiteral("source.txt"));
        const QString dest = scratch.filePath(QStringLiteral("download.txt"));
        QFile payload(src);
        if (!payload.open(QIODevice::WriteOnly) || payload.write("loopback deployment\n") != 20) return 41;
        payload.close();
        if (!call(QStringLiteral("file_list"), {}) ||
            !call(QStringLiteral("file_mkdir"), {{path, QStringLiteral("test-deploy")}}) ||
            !call(QStringLiteral("file_upload"), {{path, QStringLiteral("test-deploy/index.html")}, {local, src}}) ||
            !call(QStringLiteral("file_stat"), {{path, QStringLiteral("test-deploy/index.html")}}) ||
            !call(QStringLiteral("file_download"), {{path, QStringLiteral("test-deploy/index.html")}, {local, dest}})) return 42;
        QFile download(dest);
        if (!download.open(QIODevice::ReadOnly) || download.readAll() != "loopback deployment\n") return 43;
        return 0;
    }
    const QString populated = scratch.filePath(QStringLiteral("populated"));
    const QString empty = scratch.filePath(QStringLiteral("empty"));
    if (!QDir().mkpath(populated) || !QDir().mkpath(empty)) return 2;
    QFile file(populated + QStringLiteral("/fixture.txt"));
    if (!file.open(QIODevice::WriteOnly) || file.write("data") != 4) return 3;
    file.close();

    RemminaProfile profile;
    profile.protocol = QStringLiteral("SFTP");
    profile.sshAuth = 1;
    // No network/credentials: deliberately exercise the same KIO ListJob
    // navigation code with a local file worker.
    SftpSessionPage page(profile);
    page.resize(920, 620);
    page.show();
    auto *table = page.findChild<QTableView *>();
    auto *progress = page.findChild<QProgressBar *>(QStringLiteral("sftpListingProgress"));
    if (!table || !progress || !table->model()) return 4;

    auto waitFor = [&](const QString &prefix) {
        QEventLoop loop;
        QTimer deadline;
        deadline.setSingleShot(true);
        deadline.start(3000);
        bool success = false;
        auto connection = QObject::connect(&page, &SftpSessionPage::statusChanged,
                                            &loop, [&](const QString &message) {
            if (message.startsWith(prefix)) {
                success = true;
                loop.quit();
            } else if (message.startsWith(QStringLiteral("读取失败"))) {
                loop.quit();
            }
        });
        QObject::connect(&deadline, &QTimer::timeout, &loop, &QEventLoop::quit);
        loop.exec();
        QObject::disconnect(connection);
        return success;
    };
    const QUrl populatedUrl = QUrl::fromLocalFile(populated);
    const QUrl emptyUrl = QUrl::fromLocalFile(empty);
    SftpPageListingTest::navigate(page, populatedUrl);
    if (table->property("remminaListingState") != QStringLiteral("loading") ||
        progress->isHidden()) return 5;
    if (!waitFor(QStringLiteral("1 个项目"))) return 6;
    if (table->model()->rowCount() != 1 || !progress->isHidden() ||
        table->property("remminaListingState") != QStringLiteral("ready")) return 7;

    // Every column must describe the hovered item, not the old static
    // message about SSHFS. Metadata comes from the cached KIO listing.
    const QString fileTip = table->model()->index(0, 0).data(Qt::ToolTipRole).toString();
    if (!fileTip.contains(QStringLiteral("fixture.txt")) ||
        !fileTip.contains(QStringLiteral("文件")) ||
        !fileTip.contains(QStringLiteral("大小")) ||
        !fileTip.contains(QStringLiteral("4")) ||
        fileTip.contains(QStringLiteral("挂载到本机"))) return 17;
    for (int column = 1; column < 3; ++column)
        if (table->model()->index(0, column).data(Qt::ToolTipRole).toString() != fileTip)
            return 18;

    SftpPageListingTest::navigate(page, emptyUrl);
    if (table->property("remminaListingState") != QStringLiteral("loading") ||
        !progress->isVisible()) return 8;
    if (!waitFor(QStringLiteral("此文件夹为空"))) return 9;
    if (table->model()->rowCount() != 0 ||
        table->property("remminaListingState") != QStringLiteral("empty") ||
        !progress->isHidden()) return 10;
    const QString screenshot = qEnvironmentVariable("REMMINA_QT_TEST_SCREENSHOT_PATH");
    if (!screenshot.isEmpty() && !page.grab().save(screenshot)) return 11;

    // Revisiting a recent directory must show entries immediately, before
    // the asynchronous revalidation job has had time to finish.
    SftpPageListingTest::navigate(page, populatedUrl);
    if (table->model()->rowCount() != 1 ||
        table->property("remminaListingState") != QStringLiteral("loading")) return 12;
    if (!waitFor(QStringLiteral("1 个项目"))) return 13;

    // A new navigation must cancel/ignore any late result from the old job.
    SftpPageListingTest::navigate(page, populatedUrl);
    SftpPageListingTest::navigate(page, emptyUrl);
    if (!waitFor(QStringLiteral("此文件夹为空"))) return 14;
    if (table->model()->rowCount() != 0 ||
        table->property("remminaListingState") != QStringLiteral("empty")) return 15;
    if (table->dragEnabled() || table->dragDropMode() != QAbstractItemView::DropOnly)
        return 16;

    // Directory tooltip shows its name and type, not the metadata size of
    // the directory inode (which would misrepresent the contents total).
    if (!QDir().mkpath(populated + QStringLiteral("/docs"))) return 19;
    SftpPageListingTest::navigate(page, populatedUrl);
    if (!waitFor(QStringLiteral("2 个项目"))) return 20;
    bool foundFolder = false;
    for (int row = 0; row < table->model()->rowCount(); ++row) {
        if (table->model()->index(row, 0).data(Qt::DisplayRole).toString() != QStringLiteral("docs"))
            continue;
        foundFolder = true;
        const QString folderTip = table->model()->index(row, 0).data(Qt::ToolTipRole).toString();
        if (!folderTip.contains(QStringLiteral("docs")) ||
            !folderTip.contains(QStringLiteral("文件夹")) ||
            folderTip.contains(QStringLiteral("大小"))) return 21;
        for (int column = 1; column < 3; ++column)
            if (table->model()->index(row, column).data(Qt::ToolTipRole).toString() != folderTip)
                return 22;
    }
    if (!foundFolder) return 23;

    const auto ok = QStringLiteral("ok"), path = QStringLiteral("remote_path"),
        local = QStringLiteral("local_path"), job = QStringLiteral("job_id"),
        state = QStringLiteral("state");
    if (page.setAgentFileAccess(true) ||
        page.agentFileOperation(QStringLiteral("file_list"), {}).value(ok).toBool()) return 24;
    SftpPageListingTest::enableFixture(page, populatedUrl);
    int started = 0, finished = 0;
    QObject::connect(&page, &SftpSessionPage::agentFileActivityChanged, &app,
        [&](const QString &, bool active) { if (active) ++started; else ++finished; });
    const auto run = [&](const QString &operation, QJsonObject args) {
        auto result = page.agentFileOperation(operation, args);
        const auto id = result.value(job).toString();
        QElapsedTimer timer;
        timer.start();
        while (!id.isEmpty() && result.value(state).toString() == QStringLiteral("running") && timer.elapsed() < 5000) {
            app.processEvents();
            QThread::msleep(5);
            result = page.agentFileOperation(QStringLiteral("file_status"), {{job, id}});
        }
        if (!result.value(ok).toBool())
            qInfo() << "agent file fixture" << operation << result;
        return result;
    };
    if (run(QStringLiteral("file_list"), {}).value(QStringLiteral("entries")).toArray().size() != 2) return 25;
    if (run(QStringLiteral("file_list"), {{path, QStringLiteral("../empty")}}).value(ok).toBool()) return 26;
    if (!QFile::link(scratch.filePath(QStringLiteral("empty")), populated + QStringLiteral("/outside"))) return 27;
    if (run(QStringLiteral("file_list"), {{path, QStringLiteral("outside")}}).value(ok).toBool()) return 28;
    const auto localRoot = scratch.filePath(QStringLiteral("local-scope"));
    if (!QDir().mkpath(localRoot)) return 45;
    const auto out = localRoot + QStringLiteral("/received file.txt");
    const auto get = QStringLiteral("file_download");
    if (run(get, {{path, QStringLiteral("fixture.txt")}, {local, out}}).value(ok).toBool()) return 46;
    if (page.setAgentLocalScope(QStringLiteral("/")) || !page.setAgentLocalScope(localRoot)) return 47;
    const auto outside = scratch.filePath(QStringLiteral("outside-local.txt"));
    if (run(get, {{path, QStringLiteral("fixture.txt")}, {local, outside}}).value(ok).toBool()) return 48;
    const auto linkedParent = localRoot + QStringLiteral("/escape");
    if (!QFile::link(scratch.path(), linkedParent)) return 49;
    if (run(get, {{path, QStringLiteral("fixture.txt")}, {local, linkedParent + QStringLiteral("/bad")}}).value(ok).toBool()) return 50;
    if (!run(QStringLiteral("file_download"), {{path, QStringLiteral("fixture.txt")}, {local, out}}).value(ok).toBool()) return 29;
    QFile bytes(out);
    if (!bytes.open(QIODevice::ReadOnly) || bytes.readAll() != "data") return 30;
    bytes.close();
    if (!run(QStringLiteral("file_mkdir"), {{path, QStringLiteral("deploy")}}).value(ok).toBool()) return 31;
    const auto dest = QStringLiteral("deploy/page ü #.html");
    const auto upload = QStringLiteral("file_upload");
    QJsonObject args{{path, dest}, {local, out}, {QStringLiteral("preview"), true}};
    auto preview = run(upload, args);
    if (!preview.value(ok).toBool() || !preview.value(QStringLiteral("preview")).toBool() ||
        preview.value(QStringLiteral("destination_exists")).toBool() ||
        QFileInfo::exists(populated + QLatin1Char('/') + dest)) return 32;
    args.remove(QStringLiteral("preview"));
    if (!run(upload, args).value(ok).toBool()) return 33;
    if (!QFileInfo::exists(populated + QLatin1Char('/') + dest) || run(upload, args).value(ok).toBool()) return 34;
    args.insert(QStringLiteral("overwrite"), true);
    if (!run(upload, args).value(ok).toBool()) return 35;
    if (started != finished || started < 7) return 36;
    page.setAgentFileAccess(false);
    if (page.agentFileAccessAllowed() || !page.agentLocalScope().isEmpty() ||
        page.agentFileOperation(QStringLiteral("file_list"), {}).value(ok).toBool()) return 37;
    return 0;
}
