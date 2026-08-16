#include "profiledocument.h"
#include "sftpsessionpage.h"

#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QItemSelectionModel>
#include <QKeyEvent>
#include <QLineEdit>
#include <QTableView>
#include <QTimer>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (argc != 2)
        return 2;

    const QString path = QFileInfo(QString::fromLocal8Bit(argv[1])).absoluteFilePath();
    ProfileDocument doc;
    if (!doc.load(path))
        return 3;

    RemminaProfile profile;
    profile.filePath = path;
    profile.name = doc.value(QStringLiteral("name"));
    profile.server = doc.value(QStringLiteral("server"));
    profile.username = doc.value(QStringLiteral("username"));
    profile.protocol = doc.value(QStringLiteral("protocol"));
    bool authOk = false;
    profile.sshAuth = doc.value(QStringLiteral("ssh_auth")).toInt(&authOk);
    if (!authOk)
        profile.sshAuth = 0;
    profile.sshPrivateKey = doc.value(QStringLiteral("ssh_privatekey"));
    profile.sshCertFile = doc.value(QStringLiteral("ssh_certfile"));

    SftpSessionPage page(profile);
    auto *view = page.findChild<QTableView *>();
    auto *address = page.findChild<QLineEdit *>();
    if (!view || !address)
        return 4;

    QEventLoop initialLoop;
    QTimer initialTimeout;
    initialTimeout.setSingleShot(true);
    initialTimeout.start(10000);
    bool initialListed = false;
    auto initialConnection = QObject::connect(&page, &SftpSessionPage::statusChanged,
        &initialLoop, [&](const QString &status) {
            if (status.contains(QStringLiteral("个项目"))) {
                initialListed = true;
                initialLoop.quit();
            }
        });
    QObject::connect(&initialTimeout, &QTimer::timeout, &initialLoop, &QEventLoop::quit);
    initialLoop.exec();
    QObject::disconnect(initialConnection);
    if (!initialListed)
        return 5;

    int directoryRow = -1;
    for (int row = 0; row < view->model()->rowCount(); ++row) {
        if (view->model()->index(row, 0).data(Qt::UserRole + 2).toBool()) {
            directoryRow = row;
            break;
        }
    }
    if (directoryRow < 0)
        return 6;

    const QModelIndex directory = view->model()->index(directoryRow, 0);
    view->setCurrentIndex(directory);
    view->selectionModel()->select(directory,
        QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    const QString before = address->text();

    QEventLoop enterLoop;
    QTimer enterTimeout;
    enterTimeout.setSingleShot(true);
    enterTimeout.start(10000);
    bool entered = false;
    auto enterConnection = QObject::connect(&page, &SftpSessionPage::statusChanged,
        &enterLoop, [&](const QString &status) {
            if (status.contains(QStringLiteral("个项目")) && address->text() != before) {
                entered = true;
                enterLoop.quit();
            }
        });
    QObject::connect(&enterTimeout, &QTimer::timeout, &enterLoop, &QEventLoop::quit);

    QKeyEvent key(QEvent::KeyPress, Qt::Key_Return, Qt::NoModifier);
    QApplication::sendEvent(view, &key);
    enterLoop.exec();
    QObject::disconnect(enterConnection);
    return entered ? 0 : 7;
}
