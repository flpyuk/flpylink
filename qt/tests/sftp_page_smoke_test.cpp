#include "profiledocument.h"
#include "sftpsessionpage.h"

#include <QApplication>
#include <QAction>
#include <QEventLoop>
#include <QDragEnterEvent>
#include <QDragLeaveEvent>
#include <QDragMoveEvent>
#include <QFileInfo>
#include <QFile>
#include <QMimeData>
#include <QProcess>
#include <QSaveFile>
#include <QStandardPaths>
#include <QSplitter>
#include <QTableView>
#include <QTreeWidget>
#include <QToolButton>
#include <QLineEdit>
#include <QLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QProgressBar>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QKeySequence>
#include <QTimer>

#include <cstdio>
#include <memory>

int main(int argc, char **argv)
{
    qputenv("REMMINA_QT_TEST_NO_OPEN", QByteArrayLiteral("1"));
    QApplication app(argc, argv);
    if (argc != 2)
        return 2;

    const QString path = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
    ProfileDocument doc;
    QString error;
    if (!doc.load(path, &error))
        return 3;

    RemminaProfile profile;
    profile.filePath = path;
    profile.name = doc.value(QStringLiteral("name"));
    profile.server = doc.value(QStringLiteral("server"));
    profile.username = doc.value(QStringLiteral("username"));
    profile.protocol = doc.value(QStringLiteral("protocol"));
    bool ok = false;
    profile.sshAuth = doc.value(QStringLiteral("ssh_auth")).toInt(&ok);
    if (!ok)
        profile.sshAuth = 0;

    SftpSessionPage page(profile);
    QEventLoop loop;
    QString finalStatus;
    QString firstStatus;
    bool listingSucceeded = false;
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.start(15000);

    QObject::connect(&page, &SftpSessionPage::statusChanged, &loop,
                     [&](const QString &status) {
        if (firstStatus.isEmpty()) firstStatus = status;
        finalStatus = status;
        if (status.contains(QStringLiteral("个项目")))
            listingSucceeded = true;
        if (status.startsWith(QStringLiteral("读取失败")) || listingSucceeded)
            loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    loop.exec();

    auto *view = page.findChild<QTableView *>();
    const int rows = view && view->model() ? view->model()->rowCount() : -1;
    if (!view) return 7;
    auto *splitter = page.findChild<QSplitter *>(QStringLiteral("sftpContentTransferSplitter"));
    if (!splitter || splitter->orientation() != Qt::Vertical) return 21;
    auto *toggle = page.findChild<QToolButton *>(QStringLiteral("sftpToggleQueue"));
    if (!toggle || toggle->isChecked()) return 67;
    toggle->click();
    page.resize(1000, 720);
    if (page.layout()) page.layout()->activate();
    splitter->setSizes({520, 120});
    QApplication::processEvents();
    const QList<int> smallQueue = splitter->sizes();
    splitter->setSizes({260, 380});
    QApplication::processEvents();
    const QList<int> largeQueue = splitter->sizes();
    if (smallQueue.size() != 2 || largeQueue.size() != 2 || largeQueue[1] <= smallQueue[1]) return 22;
    std::printf("sftp-splitter-small=%d large=%d\n", smallQueue[1], largeQueue[1]);
    std::printf("sftp-page-rows=%d\n", rows);
    std::printf("sftp-page-first-status=%s\n", firstStatus.toUtf8().constData());
    std::printf("sftp-page-status=%s\n", finalStatus.toUtf8().constData());
    const auto directLabels = page.findChildren<QLabel *>(QString(), Qt::FindDirectChildrenOnly);
    std::printf("sftp-page-direct-labels=%d\n", int(directLabels.size()));
    auto *address = page.findChild<QLineEdit *>();
    if (address) std::printf("sftp-page-address=%s\n", address->text().toUtf8().constData());

    if (finalStatus.isEmpty())
        return 4;
    if (!firstStatus.startsWith(QStringLiteral("正在读取")))
        return 18;
    if (!directLabels.isEmpty())
        return 19;
    auto *busy = page.findChild<QProgressBar *>(QStringLiteral("sftpListingProgress"));
    if (!busy || busy->minimum() != 0 || busy->maximum() != 0 || !busy->isHidden()) return 39;
    if (finalStatus.startsWith(QStringLiteral("读取失败")))
        return 5;
    if (!listingSucceeded || rows < 0)
        return 6;
    if (!address || address->text() != QStringLiteral("~/"))
        return 7;

    QAction *copyAction = nullptr;
    QAction *cutAction = nullptr;
    QAction *pasteAction = nullptr;
    for (QAction *action : page.findChildren<QAction *>()) {
        if (action->shortcut().matches(QKeySequence(QKeySequence::Copy)) == QKeySequence::ExactMatch)
            copyAction = action;
        else if (action->shortcut().matches(QKeySequence(QKeySequence::Cut)) == QKeySequence::ExactMatch)
            cutAction = action;
        else if (action->shortcut().matches(QKeySequence(QKeySequence::Paste)) == QKeySequence::ExactMatch)
            pasteAction = action;
    }
    if (!copyAction || !cutAction || !pasteAction || pasteAction->isEnabled())
        return 24;

    int directoryRow = -1;
    for (int row = 0; row < rows; ++row) {
        if (view->model()->index(row, 0).data(Qt::UserRole + 2).toBool()) {
            directoryRow = row;
            break;
        }
    }
    if (directoryRow >= 0) {
        page.show();
        page.resize(1000, 720);
        QApplication::processEvents();
        const QRect targetRect = view->visualRect(view->model()->index(directoryRow, 0));
        if (!targetRect.isValid()) return 25;
        QMimeData dragData;
        dragData.setUrls({QUrl::fromLocalFile(QStringLiteral("/tmp/remmina-qt-drag-test"))});
        const QPoint targetPoint = targetRect.center();
        QDragEnterEvent enter(targetPoint, Qt::CopyAction, &dragData, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &enter);
        QDragMoveEvent move(targetPoint, Qt::CopyAction, &dragData, Qt::LeftButton, Qt::NoModifier);
        QApplication::sendEvent(view->viewport(), &move);
        const int highlightedRow = view->property("remminaDropTargetRow").toInt();
        std::printf("sftp-drop-highlight-row=%d expected=%d\n", highlightedRow, directoryRow);
        if (highlightedRow != directoryRow) return 26;
        QDragLeaveEvent leave;
        QApplication::sendEvent(view->viewport(), &leave);
        if (view->property("remminaDropTargetRow").toInt() != -1) return 27;
    }

    // Do not create a mount just to support drag-out. Drag-in upload is separate.
    if (view->dragEnabled() || view->dragDropMode() != QAbstractItemView::DropOnly)
        return 17;
    if (view->property("remminaListingState").toString() != QStringLiteral("ready"))
        return 38;
    std::printf("sftp-no-sshfs-drag-out=1\n");

    auto waitForListing = [&](const QString &expectedAddress) {
        QEventLoop navLoop;
        QTimer navTimeout;
        navTimeout.setSingleShot(true);
        navTimeout.start(15000);
        bool matched = false;
        auto connection = QObject::connect(&page, &SftpSessionPage::statusChanged, &navLoop,
            [&](const QString &status) {
                if (status.contains(QStringLiteral("个项目"))) {
                    matched = address->text() == expectedAddress;
                    navLoop.quit();
                }
            });
        QObject::connect(&navTimeout, &QTimer::timeout, &navLoop, &QEventLoop::quit);
        navLoop.exec();
        QObject::disconnect(connection);
        return matched;
    };

    if (directoryRow < 0) return 35;
    const QModelIndex directoryIndex = view->model()->index(directoryRow, 0);
    view->setCurrentIndex(directoryIndex);
    view->selectionModel()->select(directoryIndex,
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QString addressBeforeEnter = address->text();
    QKeyEvent enterEvent(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(view, &enterEvent);
    QEventLoop enterLoop;
    QTimer enterTimeout;
    enterTimeout.setSingleShot(true);
    enterTimeout.start(15000);
    bool enterNavigated = false;
    auto enterConnection = QObject::connect(&page, &SftpSessionPage::statusChanged, &enterLoop,
        [&](const QString &status) {
            if (status.contains(QStringLiteral("个项目"))) {
                enterNavigated = address->text() != addressBeforeEnter;
                enterLoop.quit();
            }
        });
    QObject::connect(&enterTimeout, &QTimer::timeout, &enterLoop, &QEventLoop::quit);
    enterLoop.exec();
    QObject::disconnect(enterConnection);
    if (!enterNavigated) return 36;
    address->setText(QStringLiteral("~/"));
    QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
    if (!waitForListing(QStringLiteral("~/"))) return 37;

    address->setText(QStringLiteral("/"));
    QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
    if (!waitForListing(QStringLiteral("sftp://") + profile.username + QStringLiteral("@") + profile.server + QStringLiteral("/")))
        return 10;
    QMouseEvent backEvent(QEvent::MouseButtonRelease, QPointF(10, 10), QPointF(10, 10),
                          Qt::BackButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &backEvent);
    if (!waitForListing(QStringLiteral("~/"))) return 11;
    QMouseEvent forwardEvent(QEvent::MouseButtonRelease, QPointF(10, 10), QPointF(10, 10),
                             Qt::ForwardButton, Qt::NoButton, Qt::NoModifier);
    QApplication::sendEvent(view->viewport(), &forwardEvent);
    if (!waitForListing(QStringLiteral("sftp://") + profile.username + QStringLiteral("@") + profile.server + QStringLiteral("/")))
        return 12;
    QApplication::sendEvent(view->viewport(), &backEvent);
    if (!waitForListing(QStringLiteral("~/"))) return 13;

    // Optional real SSH/SFTP fixture: verify the true empty-list state and
    // visible loading animation without creating FUSE/SSHFS mounts.
    const QString emptyDir = qEnvironmentVariable("REMMINA_QT_SFTP_EMPTY_DIR");
    if (!emptyDir.isEmpty()) {
        const QString emptyUrl = QStringLiteral("sftp://") + profile.username +
            QStringLiteral("@") + profile.server + emptyDir;
        address->setText(emptyDir);
        QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
        if (!waitForListing(emptyUrl)) return 40;
        if (view->model()->rowCount() != 0 ||
            view->property("remminaListingState").toString() != QStringLiteral("empty"))
            return 41;
        page.refresh();
        if (view->property("remminaListingState").toString() != QStringLiteral("loading") ||
            busy->isHidden()) return 42;
        if (!waitForListing(emptyUrl) || busy->isVisible()) return 43;
        address->setText(QStringLiteral("~/"));
        QMetaObject::invokeMethod(address, "returnPressed", Qt::DirectConnection);
        if (view->model()->rowCount() == 0) return 44; // cached home appears immediately
        if (!waitForListing(QStringLiteral("~/"))) return 45;
    }

    int fileRow = -1;
    for (int row = 0; row < rows; ++row) {
        const QString name = view->model()->index(row, 0).data().toString();
        if (name == QStringLiteral(".bashrc") || name == QStringLiteral(".profile")) {
            fileRow = row;
            break;
        }
    }
    if (fileRow < 0) return 8;
    const QModelIndex fileIndex = view->model()->index(fileRow, 0);
    view->setCurrentIndex(fileIndex);
    view->selectionModel()->select(fileIndex, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    QApplication::processEvents();
    if (!copyAction->isEnabled() || !cutAction->isEnabled()) return 28;
    page.copySelected();
    if (!pasteAction->isEnabled()) return 29;
    page.cutSelected();
    if (!pasteAction->isEnabled()) return 30;
    const QFont cutFont = view->model()->data(fileIndex, Qt::FontRole).value<QFont>();
    if (!cutFont.italic()) return 31;
    std::printf("sftp-clipboard-actions=copy,cut,paste-ready cut-visual=1\n");
    std::unique_ptr<QMimeData> dragMime(view->model()->mimeData({fileIndex}));
    if (!dragMime || dragMime->hasUrls()) return 18;
    std::printf("sftp-remote-file-uri-not-exported=1\n");
    finalStatus.clear();
    QEventLoop openLoop;
    QObject::connect(&page, &SftpSessionPage::statusChanged, &openLoop, [&](const QString &status) {
        finalStatus = status;
        if (status.startsWith(QStringLiteral("已下载")) || status.startsWith(QStringLiteral("打开失败")))
            openLoop.quit();
    });
    QTimer openTimeout;
    openTimeout.setSingleShot(true);
    openTimeout.start(15000);
    QObject::connect(&openTimeout, &QTimer::timeout, &openLoop, &QEventLoop::quit);
    page.openSelectedItem();
    openLoop.exec();
    std::printf("sftp-open-status=%s\n", finalStatus.toUtf8().constData());
    const bool openSucceeded = finalStatus.startsWith(QStringLiteral("已下载"));
    const QString openedLocalPath = page.property("remminaLastOpenedLocalPath").toString();
    if (!openSucceeded || openedLocalPath.isEmpty() || !QFileInfo::exists(openedLocalPath)) return 32;
    auto *queue = page.findChild<QTreeWidget *>(QStringLiteral("sftpTransferQueue"));
    if (!queue || queue->topLevelItemCount() < 1) return 14;
    const QStringList expectedHeaders = {QStringLiteral("操作"), QStringLiteral("名称"), QStringLiteral("大小"),
        QStringLiteral("已传输"), QStringLiteral("速度"), QStringLiteral("ETA"), QStringLiteral("进度"), QStringLiteral("状态")};
    if (queue->columnCount() != expectedHeaders.size()) return 21;
    for (int i = 0; i < expectedHeaders.size(); ++i)
        if (queue->headerItem()->text(i) != expectedHeaders.at(i)) return 22;
    QTreeWidgetItem *last = queue->topLevelItem(queue->topLevelItemCount() - 1);
    if (!last || last->text(7) != QStringLiteral("已完成")) return 15;
    if (last->text(2).isEmpty() || last->text(3).isEmpty() || last->text(4).isEmpty() ||
        last->text(5) != QStringLiteral("0 秒") || last->text(6) != QStringLiteral("100%")) return 23;
    std::printf("sftp-transfer-size=%s done=%s speed=%s eta=%s progress=%s state=%s\n",
                last->text(2).toUtf8().constData(), last->text(3).toUtf8().constData(),
                last->text(4).toUtf8().constData(), last->text(5).toUtf8().constData(),
                last->text(6).toUtf8().constData(), last->text(7).toUtf8().constData());

    qputenv("REMMINA_QT_TEST_REMOTE_EDIT_DECISION", QByteArrayLiteral("skip"));
    QString editStatus;
    QEventLoop editLoop;
    auto editConnection = QObject::connect(&page, &SftpSessionPage::statusChanged, &editLoop,
        [&](const QString &status) {
            editStatus = status;
            if (status.startsWith(QStringLiteral("保留")) && status.contains(QStringLiteral("本次不上传")))
                editLoop.quit();
        });
    QFile original(openedLocalPath);
    if (!original.open(QIODevice::ReadOnly)) return 33;
    const QByteArray originalData = original.readAll();
    original.close();
    QSaveFile edited(openedLocalPath);
    if (!edited.open(QIODevice::WriteOnly)) return 33;
    edited.write(originalData);
    edited.write("\n# remmina-qt atomic local edit watcher smoke\n");
    if (!edited.commit()) return 33;
    QTimer editTimeout;
    editTimeout.setSingleShot(true);
    editTimeout.start(5000);
    QObject::connect(&editTimeout, &QTimer::timeout, &editLoop, &QEventLoop::quit);
    editLoop.exec();
    QObject::disconnect(editConnection);
    qunsetenv("REMMINA_QT_TEST_REMOTE_EDIT_DECISION");
    std::printf("sftp-edit-watch-status=%s\n", editStatus.toUtf8().constData());
    if (!editStatus.startsWith(QStringLiteral("保留")) || !editStatus.contains(QStringLiteral("本次不上传"))) return 34;
    return openSucceeded ? 0 : 16;
}
