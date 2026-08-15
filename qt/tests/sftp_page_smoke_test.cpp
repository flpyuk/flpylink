#include "profiledocument.h"
#include "sftpsessionpage.h"

#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QTableView>
#include <QTreeWidget>
#include <QLineEdit>
#include <QMouseEvent>
#include <QItemSelectionModel>
#include <QTimer>

#include <cstdio>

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
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.start(15000);

    QObject::connect(&page, &SftpSessionPage::statusChanged, &loop,
                     [&](const QString &status) {
        finalStatus = status;
        if (status.startsWith(QStringLiteral("读取失败")) ||
            status.contains(QStringLiteral("个项目")))
            loop.quit();
    });
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    loop.exec();

    auto *view = page.findChild<QTableView *>();
    const int rows = view && view->model() ? view->model()->rowCount() : -1;
    if (!view || view->dragEnabled()) return 7;
    std::printf("sftp-page-rows=%d\n", rows);
    std::printf("sftp-page-status=%s\n", finalStatus.toUtf8().constData());
    auto *address = page.findChild<QLineEdit *>();
    if (address) std::printf("sftp-page-address=%s\n", address->text().toUtf8().constData());

    if (finalStatus.isEmpty())
        return 4;
    if (finalStatus.startsWith(QStringLiteral("读取失败")))
        return 5;
    if (!finalStatus.contains(QStringLiteral("个项目")) || rows < 0)
        return 6;
    if (!address || address->text() != QStringLiteral("~/"))
        return 7;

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
    QTreeWidgetItem *last = queue->topLevelItem(queue->topLevelItemCount() - 1);
    if (!last || last->text(3) != QStringLiteral("已完成")) return 15;
    return finalStatus.startsWith(QStringLiteral("已下载")) ? 0 : 16;
}
