#include "profiledocument.h"
#include "sftpsessionpage.h"

#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QTableView>
#include <QTimer>

#include <cstdio>

int main(int argc, char **argv)
{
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
    std::printf("sftp-page-rows=%d\n", rows);
    std::printf("sftp-page-status=%s\n", finalStatus.toUtf8().constData());

    if (finalStatus.isEmpty())
        return 4;
    if (finalStatus.startsWith(QStringLiteral("读取失败")))
        return 5;
    if (!finalStatus.contains(QStringLiteral("个项目")) || rows < 0)
        return 6;
    return 0;
}
