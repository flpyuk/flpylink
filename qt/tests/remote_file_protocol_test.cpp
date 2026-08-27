#include "sftpsessionpage.h"

#include <QApplication>
#include <QCheckBox>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);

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
