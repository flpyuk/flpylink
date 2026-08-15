#include "profiledocument.h"
#include "sftpsessionpage.h"

#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QFile>
#include <QMimeData>
#include <QProcess>
#include <QStandardPaths>
#include <QSplitter>
#include <QTableView>
#include <QTreeWidget>
#include <QLineEdit>
#include <QLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QItemSelectionModel>
#include <QTimer>

#include <cstdio>
#include <memory>

int main(int argc, char **argv)
{
    qputenv("REMMINA_QT_TEST_NO_OPEN", QByteArrayLiteral("1"));
    QApplication app(argc, argv);
    qputenv("REMMINA_QT_TEST_CLEANUP_SSHFS", "1");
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
    if (finalStatus.startsWith(QStringLiteral("读取失败")))
        return 5;
    if (!listingSucceeded || rows < 0)
        return 6;
    if (!address || address->text() != QStringLiteral("~/"))
        return 7;

    QEventLoop dragLoop;
    QTimer dragTimeout;
    dragTimeout.setSingleShot(true);
    dragTimeout.start(10000);
    QTimer dragPoll;
    dragPoll.setInterval(100);
    QObject::connect(&dragPoll, &QTimer::timeout, &dragLoop, [&] {
        if (view->dragEnabled()) dragLoop.quit();
    });
    QObject::connect(&dragTimeout, &QTimer::timeout, &dragLoop, &QEventLoop::quit);
    dragPoll.start();
    if (!view->dragEnabled()) dragLoop.exec();
    dragPoll.stop();
    if (!view->dragEnabled()) {
        std::printf("sftp-drag-failure-status=%s\n", finalStatus.toUtf8().constData());
        return 17;
    }
    std::printf("sftp-drag-enabled=1\n");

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
    std::unique_ptr<QMimeData> dragMime(view->model()->mimeData({fileIndex}));
    if (!dragMime || dragMime->urls().size() != 1) return 18;
    const QUrl dragUrl = dragMime->urls().constFirst();
    std::printf("sftp-drag-url=%s\n", dragUrl.toString().toUtf8().constData());
    if (!dragUrl.isLocalFile() || !dragUrl.toLocalFile().contains(QStringLiteral("/remmina-qt/sshfs/"))) return 19;
    QFile draggedFile(dragUrl.toLocalFile());
    bool readable = draggedFile.open(QIODevice::ReadOnly) && !draggedFile.read(16).isEmpty();
    if (!readable) {
        QProcess check;
        const QString systemdRun = QStandardPaths::findExecutable(QStringLiteral("systemd-run"));
        const QString testExe = QStandardPaths::findExecutable(QStringLiteral("test"));
        if (systemdRun.isEmpty() || testExe.isEmpty()) return 20;
        check.start(systemdRun, {QStringLiteral("--user"), QStringLiteral("--wait"),
                                 QStringLiteral("--quiet"), QStringLiteral("--collect"),
                                 testExe, QStringLiteral("-r"), dragUrl.toLocalFile()});
        if (!check.waitForFinished(3000) || check.exitCode() != 0) return 20;
    }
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
    return finalStatus.startsWith(QStringLiteral("已下载")) ? 0 : 16;
}
