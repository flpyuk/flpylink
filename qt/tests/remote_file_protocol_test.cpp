#include "sftpsessionpage.h"
#include "ftpstatjob.h"
#include <QTcpServer>

#include <QApplication>
#include <QCheckBox>

static bool controlListing(bool malformed)
{
    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) return false;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
        auto *peer = server.nextPendingConnection();
        peer->write("220-Welcome\r\n220 Ready\r\n");
        QObject::connect(peer, &QTcpSocket::readyRead, peer, [peer, malformed] {
            while (peer->canReadLine()) {
                const auto cmd = peer->readLine();
                if (cmd == "USER fixture\r\n") peer->write("331 Password\r\n");
                else if (cmd == "PASS fixture-only\r\n") peer->write("230 OK\r\n");
                else if (cmd == "PWD\r\n") peer->write("257 \"/home\"\r\n");
                else if (cmd == "CWD /sub\r\n") peer->write("250 OK\r\n");
                else if (cmd == "STAT -la\r\n") {
                    peer->write("213-STAT\r\ndrwxr-xr-x 2 user group 4096 Dec 17 10:00 .\r\n"
                                "-rw-r--r-- 1 user group 12 Dec 17 2026 a file.txt\r\n");
                    if (malformed) peer->write("unexpected status\r\n");
                    peer->write("213 End.\r\n");
                } else peer->write("500 Unexpected command\r\n");
            }
        });
    });
    QUrl url(QStringLiteral("ftp://fixture@127.0.0.1"));
    url.setPort(server.serverPort());
    if (malformed) url.setPath(QStringLiteral("/sub"));
    FtpStatJob job(url, "fixture-only", nullptr);
    job.setAutoDelete(false);
    if (!job.exec()) return malformed && job.items.size() == 1;
    return !malformed && job.directory == QStringLiteral("/home") && job.items.size() == 1 &&
           job.items.first().name == QStringLiteral("a file.txt") && job.items.first().size == 12;
}

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    if (!controlListing(false) || !controlListing(true)) return 5;
    FtpStatJob unsafe(QUrl(QStringLiteral("ftp://fixture@127.0.0.1/a%0D%0Ab")), "fixture-only", nullptr);
    unsafe.setAutoDelete(false);
    if (unsafe.exec()) return 6;

    QTcpServer server;
    if (!server.listen(QHostAddress::LocalHost)) return 7;
    QUrl endpoint(QStringLiteral("ftp://fixture@127.0.0.1"));
    endpoint.setPort(server.serverPort());
    FtpStatJob cancelled(endpoint, "fixture-only", nullptr);
    cancelled.setAutoDelete(false);
    bool delivered = false;
    QObject::connect(&cancelled, &KJob::result, [&] { delivered = true; });
    cancelled.start();
    if (!cancelled.kill(KJob::Quietly)) return 8;
    app.processEvents();
    if (delivered) return 9;

    RemminaProfile sftp;
    sftp.name = QStringLiteral("SFTP only test");
    sftp.server = QStringLiteral("example.invalid:22");
    sftp.protocol = QStringLiteral("SFTP");
    SftpSessionPage sftpPage(sftp);
    if (!sftpPage.displayName().startsWith(QStringLiteral("SFTP — ")))
        return 1;

    QCheckBox *sftpParallel = nullptr;
    for (QCheckBox *box : sftpPage.findChildren<QCheckBox *>()) {
        if (box->text() == QStringLiteral("并行下载")) {
            sftpParallel = box;
            break;
        }
    }
    if (!sftpParallel || sftpParallel->isHidden())
        return 2;

    RemminaProfile ftp;
    ftp.name = QStringLiteral("FTP test");
    ftp.server = QStringLiteral("example.invalid:21");
    ftp.protocol = QStringLiteral("FTP");
    SftpSessionPage ftpPage(ftp);
    if (!ftpPage.displayName().startsWith(QStringLiteral("FTP — ")))
        return 3;

    QCheckBox *ftpParallel = nullptr;
    for (QCheckBox *box : ftpPage.findChildren<QCheckBox *>()) {
        if (box->text() == QStringLiteral("并行下载")) {
            ftpParallel = box;
            break;
        }
    }
    if (!ftpParallel || !ftpParallel->isHidden())
        return 4;

    return 0;
}
