#include "profiledocument.h"
#include "protocolhelpers.h"
#include "rdpsessionpage.h"
#include "vncsessionpage.h"

#include <QApplication>
#include <QEventLoop>
#include <QFileInfo>
#include <QTimer>

#include <cstdio>

int main(int argc, char **argv)
{
    QApplication app(argc, argv);
    qputenv("REMMINA_QT_TEST_NO_PROMPT", "1");
    if (argc != 3) return 2;
    const QString protocol = QString::fromLocal8Bit(argv[1]).toUpper();
    const QString path = QFileInfo(QString::fromLocal8Bit(argv[2])).absoluteFilePath();
    ProfileDocument doc;
    QString error;
    if (!doc.load(path, &error)) return 3;
    const QByteArray savedPassword = lookupProfileSecret(path);
    if (savedPassword.isEmpty()) {
        std::fprintf(stderr, "saved password missing for test profile\n");
        return 6;
    }

    RemminaProfile profile;
    profile.filePath = path;
    profile.name = doc.value(QStringLiteral("name"));
    profile.server = doc.value(QStringLiteral("server"));
    profile.proxy = doc.value(QStringLiteral("flpylink_proxy"));
    profile.username = doc.value(QStringLiteral("username"));
    profile.protocol = protocol;

    QEventLoop loop;
    QTimer timeout;
    timeout.setSingleShot(true);
    timeout.start(15000);
    bool connected = false;
    bool framed = false;
    QString lastStatus;
    QSize frameSize;

    QWidget *page = nullptr;
    if (protocol == QStringLiteral("VNC")) {
        auto *vnc = new VncSessionPage(profile);
        page = vnc;
        QObject::connect(vnc, &VncSessionPage::statusChanged, &loop, [&](const QString &s) {
            lastStatus = s;
            if (s.startsWith(QStringLiteral("VNC 已连接"))) connected = true;
            if (s.contains(QStringLiteral("失败"))) loop.quit();
        });
        QObject::connect(vnc, &VncSessionPage::frameReceived, &loop, [&](const QSize &size) {
            framed = !size.isEmpty(); frameSize = size; if (connected && framed) loop.quit();
        });
    } else if (protocol == QStringLiteral("RDP")) {
        auto *rdp = new RdpSessionPage(profile);
        page = rdp;
        QObject::connect(rdp, &RdpSessionPage::statusChanged, &loop, [&](const QString &s) {
            lastStatus = s;
            if (s.startsWith(QStringLiteral("RDP 已连接"))) connected = true;
            if (s.contains(QStringLiteral("失败"))) loop.quit();
        });
        QObject::connect(rdp, &RdpSessionPage::frameReceived, &loop, [&](const QSize &size) {
            framed = !size.isEmpty(); frameSize = size; if (connected && framed) loop.quit();
        });
    } else return 4;

    page->resize(900, 600);
    page->show();
    QObject::connect(&timeout, &QTimer::timeout, &loop, &QEventLoop::quit);
    loop.exec();
    std::printf("protocol=%s connected=%d frame=%d size=%dx%d status=%s\n",
                protocol.toUtf8().constData(), connected ? 1 : 0, framed ? 1 : 0,
                frameSize.width(), frameSize.height(), lastStatus.toUtf8().constData());
    delete page;
    return connected && framed ? 0 : 5;
}
