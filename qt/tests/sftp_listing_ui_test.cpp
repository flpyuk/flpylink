#include "sftpsessionpage.h"
#include "privateagent.h"
#include "remotetexteditor.h"
#include <QMessageBox>
#include <QDialog>
#include <QPlainTextEdit>

#include <QApplication>
#include <QAction>
#include <QClipboard>
#include <QKeyEvent>
#include <QLineEdit>
#include <QSortFilterProxyModel>
#include <QDir>
#include <QDirIterator>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QElapsedTimer>
#include <QThread>
#include <QJsonArray>
#include <QSet>
#include <QProgressBar>
#include <QPointer>
#include <KJob>
#include <QLabel>
#include <QPushButton>
#include <QStandardItemModel>
#include <QTableView>
#include <QTreeWidget>
#include <QToolButton>
#include <QMenu>
#include <QCheckBox>
#include <QSplitter>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <memory>

class SftpPageListingTest {
public:
    static void navigate(SftpSessionPage &page, const QUrl &url)
    {
        page.loadUrl(url, false);
    }

    static bool manualUploadCancellation(SftpSessionPage &page, QTreeWidget &queue,
                                         const QDir &fixture)
    {
        const auto first = fixture.filePath(QStringLiteral("first/upload.txt"));
        const auto second = fixture.filePath(QStringLiteral("retry/upload.txt"));
        if (!QDir().mkpath(QFileInfo(first).path()) || !QDir().mkpath(QFileInfo(second).path()))
            return false;
        const QByteArray firstBytes = "must not appear after cancel\n";
        const QByteArray retryBytes = "valid retry\n";
        const auto put = [](const QString &path, const QByteArray &bytes) {
            QFile file(path);
            return file.open(QIODevice::WriteOnly | QIODevice::NewOnly) && file.write(bytes) == bytes.size();
        };
        if (!put(first, firstBytes) || !put(second, retryBytes))
            return false;

        // Replay four queue lifecycles: cancel-only or immediate retry,
        // with and without a pause/resume whose KIO startup is also pending.
        for (int round = 0; round < 4; ++round) {
            const auto directory = fixture.filePath(QStringLiteral("out-%1").arg(round));
            if (!QDir().mkpath(directory)) return false;
            const auto endpoint = QUrl::fromLocalFile(directory);
            const auto destination = directory + QStringLiteral("/upload.txt");
            page.uploadUrls({QUrl::fromLocalFile(first)}, endpoint);
            const QPointer<KJob> cancelled = page.selectedTransferJob();
            if (!cancelled || !page.m_cancelTransfer->isEnabled()) return false;
            if (round & 1) {
                page.m_pauseTransfer->click();
                if (!page.m_resumeTransfer->isEnabled()) return false;
                page.m_resumeTransfer->click();
                if (cancelled->isSuspended()) return false;
            }
            page.m_cancelTransfer->click();
            if (queue.topLevelItemCount() != 1 ||
                queue.topLevelItem(0)->data(0, Qt::UserRole) != QStringLiteral("cancelled"))
                return false;
            page.m_clearTransfers->click();
            if (queue.topLevelItemCount()) return false;
            if (round >= 2) page.uploadUrls({QUrl::fromLocalFile(second)}, endpoint);

            // Deliver the canceled job's already-posted startup callback even
            // if DeferredDelete would normally run first on this platform.
            if (cancelled) QCoreApplication::sendPostedEvents(cancelled, QEvent::MetaCall);
            const auto finished = [&] {
                return queue.topLevelItemCount() == 1 &&
                    queue.topLevelItem(0)->data(0, Qt::UserRole) != QStringLiteral("active");
            };
            // Exercise the posted start while the canceled CopyJob is still
            // alive. processEvents(), unlike a nested exec(), does not drain
            // the DeferredDelete posted by kill(); the result must not rely
            // on a particular ordering between dispatch and deletion.
            QElapsedTimer wait;
            wait.start();
            while (wait.elapsed() < (round < 2 ? 200 : 3500) && (round < 2 || !finished())) {
                QCoreApplication::processEvents(QEventLoop::AllEvents, 5);
                QThread::msleep(2);
            }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            if (round < 2) {
                if (QFileInfo::exists(destination) || queue.topLevelItemCount()) return false;
            } else {
                if (!finished() || queue.topLevelItem(0)->data(0, Qt::UserRole) != QStringLiteral("finished"))
                    return false;
                QFile file(destination);
                if (!file.open(QIODevice::ReadOnly) || file.readAll() != retryBytes) return false;
            }
            page.m_clearTransfers->click();
        }
        return !page.agentFileAccessAllowed();
    }

    static bool editorWorkflow(SftpSessionPage &page, const QString &path)
    {
        const auto write = [&path](const QByteArray &data) {
            QFile f(path);
            return f.open(QIODevice::WriteOnly) && f.write(data) == data.size();
        };
        const auto contents = [&path] {
            QFile f(path);
            return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
        };
        const auto wait = [&page] {
            QElapsedTimer clock;
            clock.start();
            while (!page.m_textJobs.isEmpty() && clock.elapsed() < 5000) {
                QCoreApplication::processEvents();
                QThread::msleep(5);
            }
            return page.m_textJobs.isEmpty();
        };
        if (!write("start")) return false;
        const auto url = QUrl::fromLocalFile(path);
        page.readTextFile(url);
        if (!wait()) return false;
        auto editor = page.m_textEditors.value(url);
        if (!editor || !editor->isVisible()) return false;
        auto *text = editor->findChild<QPlainTextEdit *>(QStringLiteral("remoteText"));
        auto *save = editor->findChild<QAction *>(QStringLiteral("saveRemoteDraft"));
        auto *upload = editor->findChild<QAction *>(QStringLiteral("uploadRemoteDraft"));
        if (!text || !save || !upload || text->toPlainText() != QStringLiteral("start")) return false;
        text->moveCursor(QTextCursor::End);
        text->insertPlainText(QStringLiteral(" draft"));
        save->trigger();
        page.scanOpenedRemoteFiles();
        if (!editor->pending() || contents() != "start" || !page.m_textJobs.isEmpty()) return false;
        // A same-size edit with the same timestamp must still trigger a conflict.
        if (!write("other")) return false;
        int confirmed = 0, conflicts = 0, reviewed = 0;
        const auto initialHash = editor->remoteHash();
        QTimer responder;
        QObject::connect(&responder, &QTimer::timeout, &page, [&] {
            auto *dialog = qobject_cast<QDialog *>(QApplication::activeModalWidget());
            if (!dialog) return;
            if (dialog->objectName() == QStringLiteral("remoteDraftComparison")) {
                auto *left = dialog->findChild<QPlainTextEdit *>(QStringLiteral("comparisonSnapshot"));
                auto *right = dialog->findChild<QPlainTextEdit *>(QStringLiteral("comparisonDraft"));
                auto *note = dialog->findChild<QLabel *>(QStringLiteral("comparisonNote"));
                if (!left || !right || !note || editor->busy() || !left->isReadOnly() || !right->isReadOnly() ||
                    left->toPlainText() != QStringLiteral("other") || right->toPlainText() != QStringLiteral("start draft") ||
                    !note->text().contains(QStringLiteral("已停止上传")) || contents() != "other")
                    qFatal("conflict comparison used the wrong bytes or started a write");
                ++reviewed;
                return dialog->reject();
            }
            auto *box = qobject_cast<QMessageBox *>(dialog);
            if (!box) return;
            if (box->objectName() == QStringLiteral("confirmRemoteTextUpload")) {
                ++confirmed;
                for (auto *button : box->buttons())
                    if (box->buttonRole(button) == QMessageBox::AcceptRole) return button->click();
            } else if (box->standardButtons() & QMessageBox::No) {
                ++conflicts;
                if (box->defaultButton() != box->button(QMessageBox::No)) qFatal("unsafe conflict default");
                if (conflicts == 2) {
                    auto *review = box->findChild<QPushButton *>(QStringLiteral("reviewRemoteConflict"));
                    if (!review) qFatal("missing conflict review");
                    return review->click();
                }
                if (conflicts == 3 && !write("third")) qFatal("fixture write failed");
                return box->button(conflicts == 1 ? QMessageBox::No : QMessageBox::Yes)->click();
            }
            box->reject();
        });
        responder.start(5);
        upload->trigger();
        if (!wait() || confirmed != 1 || conflicts != 1 || contents() != "other" || !editor->pending()) return false;
        upload->trigger();
        if (!wait() || confirmed != 2 || conflicts != 2 || reviewed != 1 || contents() != "other" ||
            !editor->pending() || editor->busy() || editor->remoteHash() != initialHash) return false;
        const QByteArray binary("b\0n", 3);
        if (!write(binary)) return false;
        upload->trigger();
        if (!wait() || confirmed != 3 || conflicts != 2 || contents() != binary || !editor->pending() ||
            editor->busy() || !write("other")) return false;
        // Reviewing a snapshot must not mark it synced or bypass the next hash check.
        upload->trigger();
        if (!wait() || confirmed != 4 || conflicts != 3 || contents() != "third" || !editor->pending()) return false;
        upload->trigger();
        if (!wait() || confirmed != 5 || conflicts != 4 || contents() != "start draft" || editor->pending()) return false;
        responder.stop();
        if (!page.closeTextEditors() || page.hasTextEditors()) return false;
        if (!write(QByteArray("bad\0",4))) return false;
        page.readTextFile(url);
        if (!wait() || page.hasTextEditors()) return false;
        const auto link = path + QStringLiteral(".link");
        if (!write("plain") || !QFile::link(path, link)) return false;
        page.readTextFile(QUrl::fromLocalFile(link));
        return wait() && !page.hasTextEditors() && contents() == "plain";
    }

    static void enableFixturePassword(SftpSessionPage &page)
    {
        page.m_cachedPassword = QByteArrayLiteral("fixture-only");
        page.m_passwordLoaded = true;
    }

    static bool singlePath(const SftpSessionPage &page, const QString &path)
    {
        const auto selected = page.selectedRemoteUrls();
        return selected.size() == 1 && selected.first().path() == path;
    }

    static bool places(SftpSessionPage &page)
    {
        const auto original = page.m_currentUrl;
        const auto originalGrant = page.m_agentRoot;
        const auto originalLocal = page.m_agentLocalRoot;
        QMenu menu;
        const auto fixture = [&](const QString &url) {
            page.m_currentUrl = page.m_verifiedListing = QUrl(url);
            page.populatePlaces(&menu);
        };
        fixture(QStringLiteral("sftp://dev@example.invalid/工作区/assets/"));
        menu.actions().constFirst()->trigger();
        if (page.m_places.size() != 1 || page.m_places.first().path() != QStringLiteral("/工作区/assets"))
            return false;
        fixture(QStringLiteral("sftp://dev@example.invalid/工作区/assets/"));
        const auto parents = menu.actions();
        if (parents.size() != 6 || parents.at(4)->text() != QStringLiteral("/工作区") ||
            parents.at(5)->text() != QStringLiteral("/") || parents.at(2)->isEnabled()) return false;
        for (const auto *action : parents)
            if (action->text().contains(QStringLiteral("example.invalid"))) return false;

        // A pending redirect or unsent address-bar value cannot change the
        // location selected on menu open. Never store unverified endpoints.
        page.m_currentUrl = QUrl(QStringLiteral("sftp://other.invalid/new"));
        parents.at(4)->trigger();
        parents.at(0)->trigger();
        if (page.m_places.size() != 1 || page.m_currentUrl.host() != QStringLiteral("other.invalid"))
            return false;
        for (const auto &url : {QStringLiteral("sftp://demo.invalid/other?query=fixture"),
                                QStringLiteral("sftp://demo.invalid/other#test"),
                                QStringLiteral("sftp://demo.invalid")}) {
            fixture(url);
            if (menu.actions().first()->isEnabled()) return false;
        }
        fixture(QStringLiteral("sftp://other.invalid/elsewhere"));
        for (const auto *action : menu.actions())
            if (action->text().contains(QStringLiteral("assets"))) return false;
        page.m_address->setModified(true);
        page.togglePlace();
        page.m_address->setModified(false);
        if (page.m_places.size() != 1) return false;
        for (int i = 0; i < 17; ++i) {
            fixture(QStringLiteral("sftp://dev@example.invalid/folder-%1").arg(i));
            page.togglePlace();
        }
        if (page.m_places.size() != 16 || page.m_places.first().path() != QStringLiteral("/folder-16"))
            return false;
        page.m_places.clear();
        page.m_verifiedListing = page.m_currentUrl = original;
        page.togglePlace();
        return page.m_places.size() == 1 && page.m_places.first() == original &&
            page.m_agentRoot == originalGrant && page.m_agentLocalRoot == originalLocal;
    }

    static bool visitPlace(SftpSessionPage &page)
    {
        QMenu menu;
        page.populatePlaces(&menu);
        if (menu.actions().size() < 3 || !menu.actions().at(2)->isEnabled()) return false;
        menu.actions().at(2)->trigger();
        return page.m_currentUrl == page.m_places.first() && !page.agentFileAccessAllowed();
    }

    static bool copyPathOnly(SftpSessionPage &page, QAction *copy)
    {
        // No listing or connection is opened for these synthetic URL values.
        const auto original = page.m_currentUrl;
        page.m_currentUrl = page.m_verifiedListing = QUrl(QStringLiteral("sftp://user@example.invalid"));
        const bool unknownHome = page.currentDirectoryPath().isEmpty();
        page.m_currentUrl = page.m_verifiedListing = QUrl(QStringLiteral("sftp://user@example.invalid/dir%20name?key=value#part"));
        bool pathOnly = page.currentDirectoryPath() == QStringLiteral("/dir name");
        if (QGuiApplication::platformName() == QStringLiteral("offscreen")) {
            copy->trigger();
            pathOnly = pathOnly && QApplication::clipboard()->text() == QStringLiteral("/dir name");
        }
        page.m_currentUrl = page.m_verifiedListing = original;
        return unknownHome && pathOnly;
    }

    static QDialog *review(SftpSessionPage &page, const QString &root, const QUrl &target)
    {
        page.previewDirectoryUpload(root, target);
        return page.m_uploadReview;
    }

    // Only the fixture can inject file://; production authorization forbids it.
    static void enableFixture(SftpSessionPage &page, const QUrl &url)
    {
        page.m_agentRoot = url;
    }
};

static bool manualReviewWorkflow(QApplication &app, SftpSessionPage &page, const QString &source,
                                 const QUrl &target)
{
    const auto put = [](const QString &file, const QByteArray &body) {
        QFile f(file);
        return f.open(QIODevice::WriteOnly | QIODevice::Truncate) && f.write(body) == body.size();
    };
    const auto get = [](const QString &file) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    const auto localSite = source + QStringLiteral("/manual-site");
    const auto index = localSite + QStringLiteral("/index.html");
    const auto asset = localSite + QStringLiteral("/图标 ü #.svg");
    const auto hidden = localSite + QStringLiteral("/.env");
    const auto extra = localSite + QStringLiteral("/after-review.txt");
    if (!QDir().mkpath(localSite + QStringLiteral("/empty")) ||
        !QDir().mkpath(localSite + QStringLiteral("/.git")) ||
        !put(localSite + QStringLiteral("/.git/fixture"), "not included") ||
        !put(hidden, "not included") || !put(index, "original")) return false;

    const auto wait = [&](auto done) {
        QElapsedTimer timer;
        timer.start();
        while (timer.elapsed() < 15000) {
            app.processEvents();
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            if (done()) return true;
            QThread::msleep(8);
        }
        return false;
    };
    const auto shots = qEnvironmentVariable("FLPYLINK_TEST_REVIEW_SHOT");
    const bool native = !target.isLocalFile();
    const auto destination = target.toLocalFile() + QStringLiteral("/manual-site/");
    if (!page.findChild<QAction *>(QStringLiteral("reviewUploadAction")) || page.agentFileAccessAllowed())
        return false;
    int activity = 0;
    QObject receiver;
    QObject::connect(&page, &SftpSessionPage::agentFileActivityChanged, &receiver,
                     [&](const QString &, bool) { ++activity; });
    QPointer<QDialog> dialog = SftpPageListingTest::review(page, source, target);
    if (!dialog) return false;
    const auto width = qEnvironmentVariableIntValue("FLPYLINK_TEST_REVIEW_WIDTH");
    if (width > 0) dialog->resize(width, dialog->height());
    auto *refresh = dialog->findChild<QPushButton *>(QStringLiteral("reviewRefresh"));
    auto *cancel = dialog->findChild<QPushButton *>(QStringLiteral("reviewCancel"));
    auto *apply = dialog->findChild<QPushButton *>(QStringLiteral("reviewApply"));
    auto *rows = dialog->findChild<QTableView *>(QStringLiteral("reviewRows"));
    auto *replace = dialog->findChild<QCheckBox *>(QStringLiteral("reviewOverwrite"));
    auto *filter = dialog->findChild<QLineEdit *>(QStringLiteral("reviewFilter"));
    auto *status = dialog->findChild<QLabel *>(QStringLiteral("reviewStatus"));
    if (!refresh || !apply || !cancel || !rows || !replace || !filter || !status) return false;
    const auto ready = [&](const char *where) {
        const auto ok = wait([&] { return refresh->isEnabled(); });
        qInfo() << "manual" << where << status->text() << rows->model()->rowCount() << "rows";
        return ok && !page.agentFileAccessAllowed() && page.agentLocalScope().isEmpty() && !activity;
    };
    const auto capture = [&](const QString &name) {
        app.processEvents();
        return shots.isEmpty() || dialog->grab().save(shots + name + QStringLiteral(".png"));
    };
    if (!ready("preview") || !apply->isEnabled() || replace->isChecked() ||
        rows->model()->rowCount() != 3 || (!native && QFileInfo::exists(destination)) ||
        page.agentFileOperation(QStringLiteral("file_list"), {}).value("reason_code") != "file_access_off")
        return false;

    // Neither a stopped operation nor an altered plan may create the first directory.
    apply->click();
    cancel->click();
    if (!ready("stop") || !status->text().contains(QStringLiteral("已停止")) ||
        (!native && QFileInfo::exists(destination))) return false;
    refresh->click();
    if (!ready("retry") || !put(extra, "not in the plan")) return false;
    apply->click();
    if (!ready("source changed") || !status->text().contains(QStringLiteral("清单已变化")) ||
        (!native && QFileInfo::exists(destination)) || !QFile::remove(extra)) return false;
    refresh->click();
    if (!ready("confirmed") || !apply->isEnabled()) return false;
    apply->click();
    if (!ready("install") || !status->text().contains(QStringLiteral("已上传 1")) ||
        (!native && (get(destination + QStringLiteral("index.html")) != "original" ||
        QFileInfo::exists(destination + QStringLiteral(".env")) ||
        QFileInfo::exists(destination + QStringLiteral(".git"))))) return false;

    if (!put(index, "approved revision") || !put(asset, "fixture icon")) return false;
    refresh->click();
    if (!ready("existing") || !replace->isEnabled() || replace->isChecked() ||
        !apply->isEnabled() || rows->model()->rowCount() != 2 || !capture(QStringLiteral("-preview")))
        return false;
    filter->setText(QStringLiteral("index"));
    if (rows->model()->rowCount() != 1) return false;
    filter->clear();
    apply->click();
    if (!ready("skip") || !status->text().contains(QStringLiteral("保留远端 1")) ||
        (!native && get(destination + QStringLiteral("index.html")) != "original")) return false;
    refresh->click();
    if (!ready("all existing") || apply->isEnabled() || !replace->isEnabled()) return false;
    replace->click();
    if (!apply->isEnabled() || !capture(QStringLiteral("-overwrite"))) return false;
    if (!native) {
        // A remote change between confirmation and revalidation is a hard stop.
        if (!put(destination + QStringLiteral("index.html"), "new remote content")) return false;
        apply->click();
        if (!ready("remote changed") || !status->text().contains(QStringLiteral("清单已变化")) ||
            get(destination + QStringLiteral("index.html")) != "new remote content" ||
            !capture(QStringLiteral("-changed"))) return false;
        refresh->click();
        if (!ready("check again") || replace->isChecked() || !replace->isEnabled()) return false;
        replace->click();
    }
    apply->click();
    if (!ready("explicit overwrite") || !status->text().contains(QStringLiteral("已上传 2")) ||
        (!native && (get(destination + QStringLiteral("index.html")) != "approved revision" ||
         get(destination + QStringLiteral("图标 ü #.svg")) != "fixture icon"))) return false;
    if (!native) {
        const auto link = localSite + QStringLiteral("/alias");
        if (!QFile::link(index, link)) return false;
        refresh->click();
        if (!ready("reject symbolic link") || apply->isEnabled() ||
            !status->text().contains(QStringLiteral("alias")) || !QFile::remove(link)) return false;
    }
    dialog->reject();
    if (!wait([&] { return !dialog && (!native || page.agentTransferCandidate() == target); }))
        return false;
    if (!native) {
        // A review is not an implicit authorization, nor a way to expand a
        // pre-existing grant. Only this fixture injects a file:// scope.
        const auto different = QUrl::fromLocalFile(source);
        SftpPageListingTest::enableFixture(page, different);
        auto *second = SftpPageListingTest::review(page, source, target);
        if (!second || page.agentFileScope() != different.path() ||
            page.agentFileOperation(QStringLiteral("file_list"), {}).value("reason_code") != "manual_upload_busy")
            return false;
        second->reject();
        if (page.agentFileScope() != different.path()) return false;
        page.setAgentFileAccess(false);
    }
    return !page.agentFileAccessAllowed() && page.agentLocalScope().isEmpty() && !activity;
}

static bool treeWorkflow(QApplication &app, SftpSessionPage &page, const QString &localRoot,
                         const QString &remoteParent, int count)
{
    const QString tree = localRoot + QStringLiteral("/assets-source");
    const auto tool = QStringLiteral("file_upload_tree");
    const auto status = QStringLiteral("file_status");
    const auto jobKey = QStringLiteral("job_id");
    const auto path = QStringLiteral("remote_path");
    const auto local = QStringLiteral("local_path");
    const auto state = QStringLiteral("state");
    const auto ok = QStringLiteral("ok");
    if (!QDir().mkpath(tree + QStringLiteral("/assets/empty/sub")) ||
        !QDir().mkpath(tree + QStringLiteral("/.well-known"))) return false;
    const auto write = [](const QString &file, const QByteArray &contents) {
        QFile f(file);
        return f.open(QIODevice::WriteOnly) && f.write(contents) == contents.size();
    };
    for (int i = 0; i < count; ++i) {
        const int group = qEnvironmentVariableIntValue("FLPYLINK_TEST_TREE_FLAT") ? 0 : i % 8;
        const auto dir = tree + QStringLiteral("/assets/chunk-%1").arg(group);
        if (!QDir().mkpath(dir) || !write(dir + QStringLiteral("/index-%1.dat").arg(i),
            QByteArrayLiteral("batch item:") + QByteArray::number(i) + '\n')) return false;
    }
    if (!write(tree + QStringLiteral("/.well-known/hello"), "hidden fixture") ||
        !write(tree + QStringLiteral("/file ü #.html"), QByteArray::fromHex("000126ff"))) return false;
    int start = 0, finish = 0;
    bool validToken = true;
    const auto connection = QObject::connect(&page, &SftpSessionPage::agentFileActivityChanged, &app,
        [&](const QString &token, bool active) {
            if (token.isEmpty()) validToken = false;
            if (active) ++start;
            else ++finish;
        });
    auto *banner = page.findChild<QWidget *>(QStringLiteral("agentTreeTransfer"));
    auto *title = page.findChild<QLabel *>(QStringLiteral("agentTreeTitle"));
    auto *detail = page.findChild<QLabel *>(QStringLiteral("agentTreeSummary"));
    auto *meter = page.findChild<QProgressBar *>(QStringLiteral("agentTreeProgress"));
    auto *stop = page.findChild<QPushButton *>(QStringLiteral("agentTreeStop"));
    const auto shots = qEnvironmentVariable("FLPYLINK_TEST_TREE_SHOT_PREFIX");
    bool seenProgress = false;
    bool shotFailed = false;
    const auto capture = [&](const QString &name) {
        if (!shots.isEmpty() && !page.grab().save(shots + name + QStringLiteral(".png"))) shotFailed = true;
    };
    const auto call = [&](const QString &operation, QJsonObject args, bool timed = false) {
        auto result = page.agentFileOperation(operation, args);
        const auto id = result.value(jobKey).toString();
        QElapsedTimer timer;
        timer.start();
        while (!id.isEmpty() && result.value(state).toString() == QStringLiteral("running") && timer.elapsed() < 150000) {
            app.processEvents();
            QThread::msleep(3);
            result = page.agentFileOperation(status, {{jobKey, id}});
            if (timed && !seenProgress && !meter->isHidden() &&
                meter->value() > 0 && meter->value() < meter->maximum()) {
                seenProgress = true;
                capture(QStringLiteral("-upload"));
            }
        }
        if (timed || operation == tool) qInfo() << "tree fixture" << timer.elapsed() << "ms" << result;
        return result;
    };
    const QJsonObject args{{path, remoteParent}, {local, tree}};
    const auto test = [&]() {
        if (!banner || !title || !detail || !meter || !stop) return false;
        auto previewArgs = args;
        previewArgs.insert(QStringLiteral("preview"), true);
        const auto preview = call(tool, previewArgs);
        if (!preview.value(ok).toBool() || preview.value(path).toString() != remoteParent ||
            preview.value(local).toString() != tree ||
            preview.value(QStringLiteral("resolved_remote_path")).toString() != QDir(page.agentFileScope()).filePath(remoteParent) ||
            preview.value(QStringLiteral("files_total")).toInt() != count + 2 ||
            preview.value(QStringLiteral("files_uploaded")).toInt() || preview.value(QStringLiteral("folders_created")).toInt() ||
            call(QStringLiteral("file_stat"), {{path, remoteParent}}).value(ok).toBool()) return false;
        if (banner->isHidden() || !title->text().contains(QStringLiteral("预览"))
            || !detail->text().contains(QString::number(count + 2)) || !meter->isHidden()
            || detail->text().contains(tree) || title->text().contains(remoteParent)) return false;
        capture(QStringLiteral("-preview"));
        const auto result = call(tool, args, true);
        if (!title->text().contains(QStringLiteral("已完成")) || meter->value() != count + 2
            || meter->maximum() != count + 2 || meter->isHidden() || !stop->isEnabled()
            || stop->text() != QStringLiteral("收起")) return false;
        capture(QStringLiteral("-done"));
        if (!result.value(ok).toBool() || result.value(QStringLiteral("files_uploaded")).toInt() != count + 2 ||
            result.value(QStringLiteral("directory_listings")).toInt() != 1) return false;

        const auto extraLocal = localRoot + QStringLiteral("/extra.txt");
        if (!write(extraLocal, "leave me on server") ||
            !call(QStringLiteral("file_upload"), {{path, remoteParent + QStringLiteral("/extra.txt")}, {local, extraLocal}}).value(ok).toBool())
            return false;
        if (!write(tree + QStringLiteral("/new.txt"), "only new files upload")) return false;
        const auto repeated = call(tool, args);
        if (repeated.value(state).toString() != QStringLiteral("partial") ||
            repeated.value(QStringLiteral("files_skipped_existing")).toInt() != count + 2 ||
            repeated.value(QStringLiteral("files_uploaded")).toInt() != 1 ||
            repeated.value(QStringLiteral("directory_listings")).toInt() < 2) return false;

        if (!title->text().contains(QStringLiteral("跳过")) || meter->value() != 1
            || meter->maximum() != count + 3 || !detail->text().contains(QStringLiteral("跳过 %1").arg(count + 2)))
            return false;
        capture(QStringLiteral("-skipped"));

        const auto patch = localRoot + QStringLiteral("/patch-scope");
        if (!QDir().mkpath(patch) || !write(patch + QStringLiteral("/new.txt"), "explicit overwrite")) return false;
        const auto overwritten = call(tool, {{path, remoteParent}, {local, patch}, {QStringLiteral("overwrite"), true}});
        if (!overwritten.value(ok).toBool() || overwritten.value(QStringLiteral("files_uploaded")).toInt() != 1) return false;
        if (call(tool, {{path, QStringLiteral("../escape")}, {local, tree}}).value(ok).toBool() ||
            call(tool, {{path, remoteParent}, {local, QStringLiteral("/tmp")}}).value(ok).toBool()) return false;

        const auto linkPath = tree + QStringLiteral("/unsafe-link");
        if (!QFile::link(extraLocal, linkPath)) return false;
        auto linkArgs = args;
        linkArgs.insert(path, QStringLiteral("should-not-exist"));
        const auto linked = call(tool, linkArgs);
        if (linked.value(state).toString() != QStringLiteral("failed") ||
            call(QStringLiteral("file_stat"), {{path, QStringLiteral("should-not-exist")}}).value(ok).toBool() ||
            !QFile::remove(linkPath)) return false;

        auto cancelArgs = args;
        cancelArgs.insert(path, QStringLiteral("cancelled-tree"));
        const auto pending = page.agentFileOperation(tool, cancelArgs);
        const auto id = pending.value(jobKey).toString();
        if (id.isEmpty()) return false;
        const auto cancelled = page.agentFileOperation(QStringLiteral("file_cancel"), {{jobKey, id}});
        if (cancelled.value(state).toString() != QStringLiteral("cancelled") ||
            call(QStringLiteral("file_stat"), {{path, QStringLiteral("cancelled-tree")}}).value(ok).toBool()) return false;

        auto userCancel = page.agentFileOperation(tool, cancelArgs);
        const auto stopId = userCancel.value(jobKey).toString();
        if (stopId.isEmpty() || stop->text() != QStringLiteral("停止")) return false;
        stop->click();
        userCancel = page.agentFileOperation(status, {{jobKey, stopId}});
        if (userCancel.value(state).toString() != QStringLiteral("cancelled")
            || !title->text().contains(QStringLiteral("已停止")) || !page.agentFileAccessAllowed()
            || page.agentLocalScope().isEmpty()) return false;
        stop->click();
        if (!banner->isHidden() || !title->text().isEmpty() || !detail->text().isEmpty()) return false;
        auto revokedArgs = args;
        revokedArgs.insert(path, QStringLiteral("revoked-tree"));
        if (page.agentFileOperation(tool, revokedArgs).value(jobKey).toString().isEmpty()) return false;
        page.setAgentLocalScope({});
        // Remote authorization stays, but transfer work and its badge stopped.
        app.processEvents();
        const auto denied = page.agentFileOperation(tool, revokedArgs);
        if (denied.value(ok).toBool() || denied.value(QStringLiteral("reason_code")) != QStringLiteral("local_access_off") ||
            call(QStringLiteral("file_stat"), {{path, QStringLiteral("revoked-tree")}}).value(ok).toBool()) return false;
        if (shotFailed || !banner->isHidden() || !title->text().isEmpty() || !detail->text().isEmpty()) return false;
        if (!shots.isEmpty()) qInfo() << "Live transfer progress observed:" << seenProgress;
        return validToken && start == finish;
    }();
    QObject::disconnect(connection);
    return test;
}

static bool downloadWorkflow(QApplication &app, SftpSessionPage &page, const QString &localRoot,
                             const QString &remoteParent, int count)
{
    const auto path = QStringLiteral("remote_path"), local = QStringLiteral("local_path");
    const auto ok = QStringLiteral("ok"), state = QStringLiteral("state"), token = QStringLiteral("job_id");
    const auto tool = QStringLiteral("file_download_tree"), status = QStringLiteral("file_status");
    const auto target = localRoot + QStringLiteral("/downloaded/site");
    if (!page.setAgentLocalScope(localRoot)) return false;
    const auto call = [&](QJsonObject params) {
        auto result = page.agentFileOperation(tool, params);
        const auto id = result.value(token).toString();
        QElapsedTimer clock;
        clock.start();
        while (!id.isEmpty() && result.value(state).toString() == QStringLiteral("running") && clock.elapsed() < 150000) {
            app.processEvents();
            QThread::msleep(3);
            result = page.agentFileOperation(status, {{token, id}});
        }
        qInfo() << "download tree" << clock.elapsed() << "ms" << result;
        return result;
    };
    const auto read = [](const QString &file) {
        QFile f(file);
        return f.open(QIODevice::ReadOnly) ? f.readAll() : QByteArray();
    };
    const auto preview = call({{path, remoteParent}, {local, target}, {QStringLiteral("preview"), true}});
    if (!preview.value(ok).toBool() || preview.value(path).toString() != remoteParent ||
        preview.value(local).toString() != target ||
        preview.value(QStringLiteral("resolved_remote_path")).toString() != QDir(page.agentFileScope()).filePath(remoteParent) ||
        preview.value(QStringLiteral("files_total")).toInt() != count + 4 ||
        QFileInfo::exists(target)) return false;
    const auto first = call({{path, remoteParent}, {local, target}});
    auto *title = page.findChild<QLabel *>(QStringLiteral("agentTreeTitle"));
    auto *meter = page.findChild<QProgressBar *>(QStringLiteral("agentTreeProgress"));
    if (!title || !meter || !title->text().contains(QStringLiteral("下载")) || meter->isHidden()
        || meter->value() != count + 4 || meter->maximum() != count + 4) return false;
    if (!first.value(ok).toBool() || first.value(QStringLiteral("files_downloaded")).toInt() != count + 4 ||
        !QFileInfo(target + QStringLiteral("/assets/empty/sub")).isDir() ||
        read(target + QStringLiteral("/.well-known/hello")) != "hidden fixture" ||
        read(target + QStringLiteral("/file ü #.html")) != QByteArray::fromHex("000126ff") ||
        read(target + QStringLiteral("/extra.txt")) != "leave me on server" ||
        read(target + QStringLiteral("/new.txt")) != "explicit overwrite") return false;
    for (int i = 0; i < count; ++i) {
        const int group = qEnvironmentVariableIntValue("FLPYLINK_TEST_TREE_FLAT") ? 0 : i % 8;
        const auto rel = QStringLiteral("/assets/chunk-%1/index-%2.dat").arg(group).arg(i);
        if (read(target + rel) != QByteArrayLiteral("batch item:") + QByteArray::number(i) + '\n') return false;
    }
    const auto extra = target + QStringLiteral("/local-extra.txt");
    QFile output(extra);
    if (!output.open(QIODevice::WriteOnly) || output.write("stay local") != 10) return false;
    output.close();
    if (!QFile::remove(target + QStringLiteral("/extra.txt")) ||
        !QFile::link(extra, target + QStringLiteral("/extra.txt"))) return false;
    const auto missing = target + QStringLiteral("/assets/chunk-0/index-0.dat");
    if (!QFile::remove(missing)) return false;
    const auto safePartial = call({{path, remoteParent}, {local, target}});
    if (safePartial.value(state).toString() != QStringLiteral("partial") ||
        safePartial.value(QStringLiteral("files_skipped_existing")).toInt() != count + 2 ||
        safePartial.value(QStringLiteral("files_downloaded")).toInt() != 1 ||
        read(missing) != "batch item:0\n" ||
        !QFileInfo(target + QStringLiteral("/extra.txt")).isSymLink() || read(extra) != "stay local") return false;
    if (!QFile::remove(target + QStringLiteral("/extra.txt")) || !QFile::remove(target + QStringLiteral("/new.txt")) ||
        !QFile::copy(extra, target + QStringLiteral("/new.txt"))) return false;
    const auto overwritten = call({{path, remoteParent}, {local, target}, {QStringLiteral("overwrite"), true}});
    if (!overwritten.value(ok).toBool() || read(extra) != "stay local" ||
        read(target + QStringLiteral("/new.txt")) != "explicit overwrite") return false;

    const auto badPath = call({{path, QStringLiteral("../escape")}, {local, target}});
    const auto badLocal = call({{path, remoteParent}, {local, QStringLiteral("/tmp")}});
    const auto badType = call({{path, QJsonValue::Null}, {local, target}, {QStringLiteral("preview"), true}});
    const auto reason = QStringLiteral("reason_code");
    if (badPath.value(ok).toBool() || badLocal.value(ok).toBool() || badType.contains(token) ||
        badPath.value(reason) != QStringLiteral("invalid_remote_path") ||
        badType.value(reason) != QStringLiteral("invalid_remote_path") ||
        badLocal.value(reason) != QStringLiteral("invalid_local_path")) return false;
    const auto cancelledTarget = localRoot + QStringLiteral("/cancelled-download");
    const auto start = page.agentFileOperation(tool, {{path, remoteParent}, {local, cancelledTarget}});
    const auto cancelled = page.agentFileOperation(QStringLiteral("file_cancel"), {{token, start.value(token)}});
    if (cancelled.value(state).toString() != QStringLiteral("cancelled") || QFileInfo::exists(cancelledTarget)) return false;
    const auto awaitActive = [&](const QJsonObject &pending) {
        const auto id = pending.value(token).toString();
        QElapsedTimer clock;
        clock.start();
        while (!id.isEmpty() && clock.elapsed() < 15000) {
            app.processEvents();
            const auto update = page.agentFileOperation(status, {{token, id}});
            if (update.value(QStringLiteral("files_in_flight")).toInt() > 0) return true;
            if (update.value(state).toString() != QStringLiteral("running")) return false;
            QThread::msleep(2);
        }
        return false;
    };
    const auto noStaging = [](const QString &target) {
        QDirIterator iter(target, {QStringLiteral(".flpylink-*.part")}, QDir::Hidden | QDir::Files,
                          QDirIterator::Subdirectories);
        return !iter.hasNext();
    };
    const auto inFlight = page.agentFileOperation(tool, {{path, remoteParent}, {local, cancelledTarget}});
    if (!awaitActive(inFlight)) return false;
    const auto halt = page.agentFileOperation(QStringLiteral("file_cancel"), {{token, inFlight.value(token)}});
    if (halt.value(state).toString() != QStringLiteral("cancelled") || !noStaging(cancelledTarget)) return false;
    if (qEnvironmentVariableIntValue("FLPYLINK_TEST_DOWNLOAD_BAD")) {
        const auto safe = localRoot + QStringLiteral("/refused-remote-link");
        const auto badRemote = call({{path, QStringLiteral("tree-bad")}, {local, safe}});
        if (badRemote.value(state).toString() != QStringLiteral("partial") ||
            badRemote.value(QStringLiteral("files_downloaded")).toInt() != 1 ||
            read(safe + QStringLiteral("/ordinary.txt")) != "known good" ||
            QFileInfo::exists(safe + QStringLiteral("/escape")) ||
            QFileInfo::exists(safe + QStringLiteral("/escape-dir"))) return false;
        const auto nestedLink = call({{path, QStringLiteral("tree-bad/escape-dir")}, {local, safe}});
        if (nestedLink.value(state).toString() != QStringLiteral("failed")) return false;
    }
    const auto revoked = localRoot + QStringLiteral("/revoked-download");
    const auto pending = page.agentFileOperation(tool, {{path, remoteParent}, {local, revoked}});
    if (!awaitActive(pending)) return false;
    page.setAgentLocalScope({});
    app.processEvents();
    return page.agentFileOperation(status, {{token, pending.value(token)}}).value(state).toString() ==
               QStringLiteral("cancelled") && noStaging(revoked);
}

static bool loopbackPages(QApplication &app, SftpSessionPage &page)
{
    QSet<QString> missing;
    for (int i = 0; i < 391; ++i) missing.insert(QStringLiteral("页面 %1 #.html").arg(i));
    auto batch = page.agentFileOperation(QStringLiteral("file_list"),
        {{"remote_path", "listing"}, {"page_size", 57}});
    const auto id = batch.value("job_id").toString();
    if (id.isEmpty()) return false;
    QElapsedTimer timer;
    timer.start();
    while (batch.value("state") == "running" && timer.elapsed() < 15000) {
        app.processEvents();
        QThread::msleep(5);
        batch = page.agentFileOperation(QStringLiteral("file_status"), {{"job_id", id}});
    }
    for (int i = 0; i < 7; ++i) {
        const auto entries = batch.value("entries").toArray();
        if (!batch.value("ok").toBool() || batch.value("state") != "completed" ||
            batch.value("job_id") != id || batch.value("total_entries").toInt() != 391 ||
            batch.value("offset").toInt(-1) != 57 * i || entries.size() != (i < 6 ? 57 : 49)) return false;
        for (const auto &entry : entries)
            if (!missing.remove(entry.toObject().value("name").toString())) return false;
        if (i == 6) return missing.isEmpty() && !batch.value("has_more").toBool() && !batch.contains("next_offset");
        if (!batch.value("has_more").toBool() || batch.value("next_offset").toInt() != 57 * (i + 1)) return false;
        batch = page.agentFileOperation(QStringLiteral("file_list_page"),
            {{"job_id", id}, {"offset", batch.value("next_offset")}});
    }
    return false;
}

int main(int argc, char **argv)
{
    QCoreApplication::setAttribute(Qt::AA_DontUseNativeDialogs);
    QApplication app(argc, argv);
    QTemporaryDir scratch;
    if (!scratch.isValid()) return 1;
    if (argc == 5) {
        RemminaProfile remote;
        remote.protocol = QString::fromLocal8Bit(argv[1]);
        remote.server = QString::fromLocal8Bit(argv[2]);
        remote.username = QString::fromLocal8Bit(argv[3]);
        remote.proxy = qEnvironmentVariable("FLPYLINK_TEST_PROXY");
        remote.sshAuth = 2;  // isolated loopback runner provides an ephemeral ssh-agent
        const QString root = QString::fromLocal8Bit(argv[4]);
#ifdef Q_OS_LINUX
        // Match production main(): KIO must use the environment's original
        // agent for this profile, not the GUI's empty private one.
        PrivateAgent agent;
        if (remote.protocol == QStringLiteral("SFTP") && !agent.start()) return 53;
#endif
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
        if (!remoteRoot.isValid() || remoteRoot.scheme() != url.scheme()) return 40;
#ifdef Q_OS_LINUX
        std::unique_ptr<SftpSessionPage> privateTab;
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_AUTH_POOLS") == 1) {
            if (remote.protocol != QStringLiteral("SFTP") || url.host() != QStringLiteral("127.0.0.1") ||
                QDir::currentPath() != QStringLiteral("/tmp/flpy-fixture")) return 146;
            auto alternate = remote;
            alternate.sshAuth = 1;
            alternate.sshPrivateKey = QStringLiteral("/tmp/flpy-fixture/alternate");
            privateTab = std::make_unique<SftpSessionPage>(alternate);
            timer.restart();
            while (!privateTab->agentTransferCandidate().isValid() && timer.elapsed() < 15000) {
                app.processEvents();
                QThread::msleep(10);
            }
            if (!privateTab->agentTransferCandidate().isValid() ||
                privateTab->agentTransferCandidate().scheme() != url.scheme() ||
                privateTab->agentFileAccessAllowed() || live.agentTransferCandidate() != remoteRoot)
                return 147;
        }
#endif
        QUrl other = remoteRoot;
        other.setPath(other.path() + QStringLiteral("/not-confirmed"));
        if (live.setAgentTransferScope(other, scratch.path()) ||
            live.setAgentTransferScope(remoteRoot, QDir::homePath()) ||
            live.agentFileAccessAllowed() || !live.agentLocalScope().isEmpty()) return 54;
        if (!manualReviewWorkflow(app, live, scratch.filePath(QStringLiteral("manual-source")), remoteRoot))
            return 139;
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
        download.close();
        if (qEnvironmentVariableIntValue("FLPYLINK_TEST_LISTING_FIXTURE") && !loopbackPages(app, live)) return 58;
        const int bulk = qEnvironmentVariableIntValue("FLPYLINK_TEST_TREE_FILES");
        if (bulk > 0 && !treeWorkflow(app, live, scratch.path(), QStringLiteral("tree-site"), bulk)) return 56;
        if (bulk > 0 && !downloadWorkflow(app, live, scratch.path(), QStringLiteral("tree-site"), bulk)) return 57;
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
    const int fontSize = qEnvironmentVariableIntValue("FLPYLINK_TEST_LISTING_FONT_PT");
    if (fontSize > 0) {
        auto font = app.font();
        font.setPointSize(fontSize);
        app.setFont(font);
    }
    if (qEnvironmentVariableIntValue("FLPYLINK_TEST_LISTING_DARK")) {
        QPalette dark(QColor(48, 51, 56));
        dark.setColor(QPalette::Base, QColor(35, 38, 42));
        dark.setColor(QPalette::AlternateBase, QColor(56, 61, 68));
        dark.setColor(QPalette::Highlight, QColor(82, 166, 218));
        dark.setColor(QPalette::HighlightedText, Qt::black);
        app.setPalette(dark);
    }
    SftpSessionPage page(profile);
    const int width = qEnvironmentVariableIntValue("FLPYLINK_TEST_LISTING_WIDTH");
    page.resize(width > 0 ? width : 920, 620);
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

    auto *queue = page.findChild<QTreeWidget *>(QStringLiteral("sftpTransferQueue"));
    auto *toggle = page.findChild<QToolButton *>(QStringLiteral("sftpToggleQueue"));
    auto *parallel = page.findChild<QCheckBox *>(QStringLiteral("sftpParallelDownloads"));
    auto *splitter = page.findChild<QSplitter *>(QStringLiteral("sftpContentTransferSplitter"));
    if (!queue || !toggle || !parallel || !splitter || queue->isVisible() ||
        !parallel->isVisible() || !toggle->isVisible() || toggle->isChecked()) return 83;
    // Simulate adding/removing queue rows, without a transfer or a real endpoint.
    new QTreeWidgetItem(queue, QStringList{QStringLiteral("下载"), QStringLiteral("fixture.txt")});
    app.processEvents();
    if (!queue->isVisible() || !toggle->isChecked() || !parallel->isVisible()) return 84;
    const QString queueScreenshot = qEnvironmentVariable("FLPYLINK_TEST_LISTING_QUEUE_SCREENSHOT");
    if (!queueScreenshot.isEmpty() && !page.grab().save(queueScreenshot)) return 89;
    splitter->setSizes({530, 130});
    const int small = splitter->sizes().at(1);
    splitter->setSizes({300, 360});
    const int large = splitter->sizes().at(1);
    if (large <= small) return 85;
    toggle->click();
    new QTreeWidgetItem(queue, QStringList{QStringLiteral("上传"), QStringLiteral("preview.html")});
    app.processEvents();
    if (queue->isVisible() || toggle->isChecked() || !parallel->isVisible()) return 86;
    toggle->click();
    app.processEvents();
    if (!queue->isVisible() || splitter->sizes().at(1) <= small) return 87;
    delete queue->takeTopLevelItem(1);
    delete queue->takeTopLevelItem(0);
    app.processEvents();
    if (queue->isVisible() || toggle->isChecked() || !parallel->isVisible()) return 88;

    auto *notice = page.findChild<QWidget *>(QStringLiteral("sftpListingNotice"));
    auto *retry = page.findChild<QPushButton *>(QStringLiteral("sftpRetryListing"));
    if (!notice || !retry || !notice->isHidden()) return 70;
    auto *reasonLabel = notice->findChild<QLabel *>();
    if (!reasonLabel || reasonLabel->textFormat() != Qt::PlainText) return 80;
    const QString missingDir = scratch.filePath(QStringLiteral("not-yet-created"));
    SftpPageListingTest::navigate(page, QUrl::fromLocalFile(missingDir));
    if (!waitFor(QStringLiteral("读取失败")) || notice->isHidden() ||
        retry->focusPolicy() == Qt::NoFocus ||
        table->property("remminaListingState") != QStringLiteral("error")) return 71;
    if (!reasonLabel->text().contains(QStringLiteral("目录不存在")) ||
        reasonLabel->text().contains(missingDir)) return 81;
    const auto errorScreenshot = qEnvironmentVariable("FLPYLINK_TEST_LISTING_ERROR_SCREENSHOT");
    if (!errorScreenshot.isEmpty() && !page.grab().save(errorScreenshot)) return 73;
    if (!QDir().mkpath(missingDir)) return 74;
    retry->click();
    if (!waitFor(QStringLiteral("此文件夹为空")) || !notice->isHidden() ||
        table->property("remminaListingState") != QStringLiteral("empty")) return 75;

    SftpPageListingTest::navigate(page, QUrl::fromLocalFile(file.fileName()));
    if (!waitFor(QStringLiteral("读取失败")) || notice->isHidden() ||
        !reasonLabel->text().contains(QStringLiteral("指向文件")) ||
        reasonLabel->text().contains(file.fileName())) return 82;

    if (!QDir().rename(populated, populated + QStringLiteral("-parked"))) return 76;
    SftpPageListingTest::navigate(page, populatedUrl);
    if (!waitFor(QStringLiteral("读取失败")) || notice->isHidden() ||
        !reasonLabel->text().contains(QStringLiteral("上次缓存")) ||
        table->model()->rowCount() != 1) return 77;
    if (!QDir().rename(populated + QStringLiteral("-parked"), populated)) return 78;
    retry->setFocus();
    retry->click();
    if (!waitFor(QStringLiteral("1 个项目")) || !notice->isHidden() ||
        (page.isActiveWindow() && !table->hasFocus())) return 79;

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

    if (!SftpPageListingTest::manualUploadCancellation(page, *queue, QDir(scratch.filePath(QStringLiteral("upload-cancel")))))
        return 119;

    // Directory tooltip shows its name and type, not the metadata size of
    // the directory inode (which would misrepresent the contents total).
    if (!QDir().mkpath(populated + QStringLiteral("/docs"))) return 19;
    SftpPageListingTest::navigate(page, populatedUrl);
    if (!waitFor(QStringLiteral("2 个项目"))) return 20;
    const QString populatedScreenshot = qEnvironmentVariable("FLPYLINK_TEST_LISTING_POPULATED_SCREENSHOT");
    if (!populatedScreenshot.isEmpty() && !page.grab().save(populatedScreenshot)) return 90;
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

    // Real KIO local fixtures only. Sorting/filtering must never mutate the
    // authoritative directory or route an action to a hidden row.
    const auto sample = scratch.filePath(QStringLiteral("site"));
    const QString folder = QStringLiteral("预览 [A]"), other = QStringLiteral("assets");
    if (!QDir().mkpath(sample + '/' + folder) || !QDir().mkpath(sample + '/' + other)) return 91;
    const QString htmlName = QStringLiteral("首页 [A].html");
    for (const auto &name : {htmlName, QStringLiteral("theme.css"), QStringLiteral("<b>plain.md")}) {
        QFile item(sample + '/' + name);
        const QByteArray bytes(name == htmlName ? 728 : 15022, 'x');
        if (!item.open(QIODevice::WriteOnly) || item.write(bytes) != bytes.size()) return 92;
    }
    const auto sampleUrl = QUrl::fromLocalFile(sample);
    SftpPageListingTest::navigate(page, sampleUrl);
    auto *filter = page.findChild<QLineEdit *>(QStringLiteral("sftpNameFilter"));
    auto *count = page.findChild<QLabel *>(QStringLiteral("sftpFilterSummary"));
    auto *copyPath = page.findChild<QAction *>(QStringLiteral("sftpCopyDirectoryPath"));
    auto *details = page.findChild<QWidget *>(QStringLiteral("sftpDetails"));
    auto *title = page.findChild<QLabel *>(QStringLiteral("sftpDetailName"));
    auto *summary = page.findChild<QLabel *>(QStringLiteral("sftpDetailSummary"));
    auto *location = page.findChild<QLineEdit *>(QStringLiteral("sftpDetailPath"));
    auto *proxy = qobject_cast<QSortFilterProxyModel *>(table->model());
    if (!filter || !count || !copyPath || !details || !title || !summary || !location || !proxy ||
        copyPath->isEnabled() || !waitFor(QStringLiteral("5 个项目")) || !copyPath->isEnabled()) return 93;
    if (!SftpPageListingTest::copyPathOnly(page, copyPath)) return 94;
    if (!SftpPageListingTest::places(page)) return 141;
    SftpPageListingTest::navigate(page, emptyUrl);
    if (!waitFor(QStringLiteral("此文件夹为空")) || !SftpPageListingTest::visitPlace(page) ||
        !waitFor(QStringLiteral("5 个项目"))) return 142;
    app.processEvents();
    if (table->wordWrap()) return 111;
    for (int column : {1, 2}) {
        for (int row = 0; row < proxy->rowCount(); ++row) {
            const QString text = proxy->index(row, column).data().toString();
            if (table->columnWidth(column) < table->fontMetrics().horizontalAdvance(text)) return 112;
        }
    }
    const auto sendKey = [](QWidget *target, int code, Qt::KeyboardModifiers mods = Qt::NoModifier) {
        QKeyEvent key(QEvent::KeyPress, code, mods);
        QApplication::sendEvent(target, &key);
    };
    const auto capture = [&](const char *variable) {
        const auto filename = qEnvironmentVariable(variable);
        app.processEvents();
        return filename.isEmpty() || page.grab().save(filename);
    };
    const auto foldersFirst = [&] {
        QSet<QString> folders{folder, other};
        for (int i = 0; i < 2; ++i)
            if (!folders.remove(proxy->index(i, 0).data().toString())) return false;
        return folders.isEmpty();
    };
    table->sortByColumn(1, Qt::AscendingOrder);
    if (!foldersFirst() || proxy->index(2, 0).data().toString() != htmlName) return 138;
    table->sortByColumn(1, Qt::DescendingOrder);
    if (!foldersFirst() || proxy->index(4, 0).data().toString() != htmlName) return 139;
    table->sortByColumn(0, Qt::AscendingOrder);
    if (!capture("FLPYLINK_TEST_LISTING_COLUMNS_SCREENSHOT")) return 113;
    table->setFocus();
    table->selectRow(0);
    if (!QMetaObject::invokeMethod(&page, "showFileFilter", Qt::DirectConnection) ||
        !filter->isVisible() || !filter->hasFocus()) return 95;
    filter->setText(QStringLiteral("[a]"));
    if (proxy->rowCount() != 2 || proxy->sourceModel()->rowCount() != 5 || count->text() != QStringLiteral("2 / 5") ||
        table->selectionModel()->hasSelection() || table->currentIndex().isValid() ||
        !capture("FLPYLINK_TEST_LISTING_FILTERED_SCREENSHOT")) return 96;
    filter->setText(QStringLiteral("首页"));
    if (proxy->rowCount() != 1 || proxy->index(0, 0).data().toString() != htmlName) return 97;
    sendKey(filter, Qt::Key_Return);
    if (!table->hasFocus() || queue->topLevelItemCount() || page.agentFileAccessAllowed()) return 110;
    table->selectRow(0);
    sendKey(table, Qt::Key_Return, Qt::AltModifier);
    if (!details->isVisible() || title->text() != htmlName || !summary->text().contains(QStringLiteral("728 字节")) ||
        location->text() != sample + '/' + htmlName || !location->isReadOnly() || queue->topLevelItemCount() ||
        !capture("FLPYLINK_TEST_LISTING_DETAILS_SCREENSHOT")) return 98;
    page.showFileFilter();
    if (app.platformName() == QStringLiteral("offscreen")) {
        sendKey(filter, Qt::Key_C, Qt::ControlModifier);
        if (app.clipboard()->text() != QStringLiteral("首页")) return 99;
        app.clipboard()->setText(QStringLiteral("<b>"));
        sendKey(filter, Qt::Key_V, Qt::ControlModifier);
    } else filter->setText(QStringLiteral("<b>"));
    if (filter->text() != QStringLiteral("<b>") || proxy->rowCount() != 1 || details->isVisible() ||
        table->selectionModel()->hasSelection() || table->currentIndex().isValid()) return 100;
    table->selectRow(0);
    sendKey(table, Qt::Key_Return, Qt::AltModifier);
    if (!title->text().startsWith(QStringLiteral("<b>")) || title->textFormat() != Qt::PlainText) return 101;
    filter->setText(QStringLiteral(".*"));
    if (proxy->rowCount() || proxy->sourceModel()->rowCount() != 5 || table->currentIndex().isValid() ||
        count->text() != QStringLiteral("0 / 5") || details->isVisible() ||
        !capture("FLPYLINK_TEST_LISTING_NO_MATCH_SCREENSHOT")) return 102;
    sendKey(filter, Qt::Key_Escape);
    if (filter->isVisible() || !filter->text().isEmpty() || !table->hasFocus() || proxy->rowCount() != 5) return 103;
    sendKey(table, Qt::Key_F, Qt::ControlModifier);
    if (!filter->hasFocus()) return 104;
    filter->setText(QStringLiteral("预览"));
    SftpPageListingTest::navigate(page, sampleUrl);
    if (proxy->rowCount() != 1 || copyPath->isEnabled() || !count->text().contains(QStringLiteral("缓存")) ||
        !waitFor(QStringLiteral("5 个项目")) || !copyPath->isEnabled() || count->text() != QStringLiteral("1 / 5")) return 105;
    page.refresh(); // Explicit refresh bypasses the cache, preserving only the user's query.
    if (proxy->rowCount() || copyPath->isEnabled() || filter->text() != QStringLiteral("预览") ||
        !waitFor(QStringLiteral("5 个项目")) || proxy->rowCount() != 1 || !copyPath->isEnabled()) return 109;
    table->sortByColumn(0, Qt::DescendingOrder);
    table->selectRow(0);
    if (!SftpPageListingTest::singlePath(page, sample + '/' + folder)) return 106;
    page.openSelectedItem();
    if (filter->isVisible() || !filter->text().isEmpty() || !waitFor(QStringLiteral("此文件夹为空")) ||
        proxy->rowCount() || proxy->sourceModel()->rowCount() || queue->topLevelItemCount() || page.agentFileAccessAllowed())
        return 107;
    SftpPageListingTest::navigate(page, populatedUrl);
    if (!waitFor(QStringLiteral("2 个项目"))) return 108;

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
    const auto listOp = QStringLiteral("file_list"), pageOp = QStringLiteral("file_list_page");
    const auto countKey = QStringLiteral("page_size"), offsetKey = QStringLiteral("offset");
    QJsonObject continuation;
    {
        // A deployment larger than the previous 250-row ceiling. Drop the
        // directory before paging, proving there is no second remote read.
        QTemporaryDir site(populated + QStringLiteral("/assets-XXXXXX"));
        if (!site.isValid()) return 121;
        const QString relative = QFileInfo(site.path()).fileName();
        QSet<QString> expected;
        for (int i = 0; i < 1517; ++i) {
            const QString name = QStringLiteral("页面 %1.html").arg(i);
            QFile file(site.filePath(name));
            if (!file.open(QIODevice::NewOnly | QIODevice::WriteOnly)) return 122;
            expected.insert(name);
        }
        const int before = started;
        for (const auto &bad : QJsonArray{0, -1, 251, 2.5, true, "40", QJsonValue::Null}) {
            if (page.agentFileOperation(listOp, {{countKey, bad}}).value("reason_code") != "invalid_page_size")
                return 123;
        }
        if (before != started) return 124;
        auto batch = run(listOp, {{path, relative}, {countKey, 73}});
        if (!site.remove() || !batch.value(ok).toBool() || batch.value("total_entries").toInt() != 1517 ||
            batch.value("omitted_entries").toInt(-1) || !batch.value("truncated").toBool()) return 125;
        const auto snapshotId = batch.value(job);
        int observed = 0;
        for (;;) {
            if (!batch.value(ok).toBool() || batch.value(job) != snapshotId || batch.value(state) != "completed" ||
                batch.value(offsetKey).toInt(-1) != observed || batch.value(countKey).toInt() != 73) return 126;
            const auto entries = batch.value("entries").toArray();
            if (entries.isEmpty() || entries.size() > 73) return 127;
            for (const auto &entry : entries)
                if (!expected.remove(entry.toObject().value("name").toString())) return 128;
            observed += entries.size();
            if (!batch.value("has_more").toBool()) break;
            if (batch.value("next_offset").toInt() != observed) return 129;
            continuation = {{job, snapshotId}, {offsetKey, observed}};
            batch = page.agentFileOperation(pageOp, continuation);
            if (batch != page.agentFileOperation(pageOp, continuation)) return 130;
        }
        if (observed != 1517 || !expected.isEmpty() || batch.contains("next_offset") ||
            batch.value("truncated").toBool(true) || started != before + 1) return 131;
        for (const auto &bad : QJsonArray{0, 1, -1, 1517, 73.5, "73", true, QJsonValue::Null}) {
            const auto wrong = page.agentFileOperation(pageOp, {{job, snapshotId}, {offsetKey, bad}});
            if (wrong.value("reason_code") != "invalid_offset" || wrong.contains("entries")) return 132;
        }
        // A fifth multi-page listing expires the least recently visited one.
        for (int i = 0; i < 4; ++i) {
            const auto small = run(listOp, {{countKey, 1}});
            if (!small.value("has_more").toBool()) return 135;
            if (i == 3) {
                if (page.agentFileOperation(pageOp, continuation).value("reason_code") != "listing_expired")
                    return 136;
                continuation = {{job, small.value(job)}, {offsetKey, 1}};
                if (!page.agentFileOperation(pageOp, continuation).value(ok).toBool()) return 137;
            }
        }
        AgentFileListing bounded(250);
        bounded.append({{"name", QString(401, QLatin1Char('x'))}});
        for (int i = 0; i <= AgentFileListing::MaxRows; ++i)
            bounded.append({{"name", QString::number(i)}});
        const auto last = bounded.page({}, 8000);
        if (last.value("omitted_entries").toInt() != 2 || last.value("has_more").toBool(true) ||
            !last.value("truncated").toBool() || last.value("entries").toArray().size() != 192) return 133;
    }
    if (run(QStringLiteral("file_list"), {{path, QStringLiteral("../empty")}}).value(ok).toBool()) return 26;
    if (!QFile::link(scratch.filePath(QStringLiteral("empty")), populated + QStringLiteral("/outside"))) return 27;
    if (run(QStringLiteral("file_list"), {{path, QStringLiteral("outside")}}).value(ok).toBool()) return 28;
    const auto localRoot = scratch.filePath(QStringLiteral("local-scope"));
    if (!QDir().mkpath(localRoot)) return 45;
    const auto out = localRoot + QStringLiteral("/received file.txt");
    const auto get = QStringLiteral("file_download");
    const auto reason = QStringLiteral("reason_code");
    if (run(get, {{path, QStringLiteral("fixture.txt")}, {local, out}}).value(reason) != QStringLiteral("local_access_off")) return 46;
    if (!page.setAgentLocalScope(QStringLiteral("/")) ||
        !run(get, {{path, QStringLiteral("fixture.txt")}, {local, out}, {"preview", true}}).value(ok).toBool() ||
        !page.setAgentLocalScope(localRoot)) return 47;
    const auto outside = scratch.filePath(QStringLiteral("outside-local.txt"));
    if (run(get, {{path, QStringLiteral("fixture.txt")}, {local, outside}}).value(reason) != QStringLiteral("invalid_local_path")) return 48;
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
    const int volume = qBound(40, qEnvironmentVariableIntValue("FLPYLINK_TEST_LOCAL_BATCH"), 2000);
    if (!treeWorkflow(app, page, localRoot, QStringLiteral("tree-site"), volume)) return 56;
    if (!downloadWorkflow(app, page, localRoot, QStringLiteral("tree-site"), volume)) return 65;
    if (!QFileInfo(populated + QStringLiteral("/tree-site/assets/empty/sub")).isDir() ||
        !QFileInfo::exists(populated + QStringLiteral("/tree-site/extra.txt"))) return 57;
    if (!page.setAgentLocalScope(localRoot)) return 58;
    const auto patch = localRoot + QStringLiteral("/patch-scope");
    const auto remoteLink = populated + QStringLiteral("/remote-link");
    if (!QFile::link(empty, remoteLink)) return 59;
    const auto blocked = run(QStringLiteral("file_upload_tree"),
        {{path, QStringLiteral("remote-link")}, {local, patch}, {QStringLiteral("overwrite"), true}});
    if (blocked.value(state).toString() != QStringLiteral("failed") ||
        QFileInfo::exists(empty + QStringLiteral("/new.txt"))) return 60;
    const auto linkLeaf = populated + QStringLiteral("/tree-site/new.txt");
    const auto outsideLeaf = empty + QStringLiteral("/unchanged.txt");
    QFile external(outsideLeaf);
    if (!external.open(QIODevice::WriteOnly) || external.write("outside") != 7) return 61;
    external.close();
    if (!QFile::remove(linkLeaf) || !QFile::link(outsideLeaf, linkLeaf)) return 62;
    const auto leafBlocked = run(QStringLiteral("file_upload_tree"),
        {{path, QStringLiteral("tree-site")}, {local, patch}, {QStringLiteral("overwrite"), true}});
    if (leafBlocked.value(state).toString() != QStringLiteral("failed") ||
        !external.open(QIODevice::ReadOnly) || external.readAll() != "outside") return 63;
    external.close();
    page.setAgentFileAccess(false);
    const auto previous = QJsonObject{{job, preview.value(job)}};
    if (page.agentFileAccessAllowed() || !page.agentFileScope().isEmpty() || !page.agentLocalScope().isEmpty() ||
        page.agentFileOperation(QStringLiteral("file_list"), {}).value(ok).toBool() ||
        page.agentFileOperation(QStringLiteral("file_status"), previous).value(reason) != QStringLiteral("file_access_off")) return 37;
    // A grant on the same tab cannot restore results from the previous scope.
    SftpPageListingTest::enableFixture(page, emptyUrl);
    const auto oldPage = page.agentFileOperation(pageOp, continuation);
    if (oldPage.value("reason_code") != "listing_expired" || oldPage.contains("entries")) return 134;
    const auto stale = page.agentFileOperation(QStringLiteral("file_status"), previous);
    if (stale.value(ok).toBool() || stale.contains(path) || stale.contains(local)) return 66;
    if (!SftpPageListingTest::editorWorkflow(page, scratch.filePath(QStringLiteral("draft.txt")))) return 101;
    page.setAgentFileAccess(false);
    const auto site = scratch.filePath(QStringLiteral("preview-destination"));
    if (!QDir().mkpath(site)) return 137;
    const auto target = QUrl::fromLocalFile(site);
    SftpPageListingTest::navigate(page, target);
    if (!waitFor(QStringLiteral("此文件夹为空")) ||
        !manualReviewWorkflow(app, page, scratch.filePath(QStringLiteral("manual-source")), target)) return 138;
    return 0;
}
