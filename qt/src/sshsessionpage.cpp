#include "sshsessionpage.h"

#include <qtermwidget.h>

#ifdef REMMINA_HAVE_KIO
#include "sftpwindow.h"
#endif

#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFontDatabase>
#include <QMessageBox>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QUrl>
#include <QVBoxLayout>

SshSessionPage::SshSessionPage(RemminaProfile profile, QWidget *parent)
    : QWidget(parent), m_profile(std::move(profile))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    m_terminal = new QTermWidget(0, this);
    layout->addWidget(m_terminal);
    m_terminal->setHistorySize(10000);
    m_terminal->setScrollBarPosition(QTermWidgetInterface::ScrollBarRight);
    m_terminal->setTerminalFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_terminal->setBlinkingCursor(true);
    m_terminal->setMargin(4);
    m_terminal->setAutoClose(false);
    if (m_terminal->getAvailableColorSchemes().contains(QStringLiteral("BreezeModified")))
        m_terminal->setColorScheme(QStringLiteral("BreezeModified"));

    connect(m_terminal, &QTermWidget::finished, this, &SshSessionPage::onFinished);
    connect(m_terminal, &QTermWidget::titleChanged, this, [this] {
        const QString title = m_terminal->title().trimmed();
        if (!title.isEmpty())
            emit displayTitleChanged(title);
    });
    connect(m_terminal, &QTermWidget::urlActivated, this,
            [](const QUrl &url, bool) { QDesktopServices::openUrl(url); });

    startSession();
}

QString SshSessionPage::displayName() const
{
    return m_profile.name.isEmpty() ? m_profile.server : m_profile.name;
}
void SshSessionPage::splitServer(const QString &server, QString *host, QString *port)
{
    QString value = server.trimmed();
    *host = value;
    port->clear();
    if (value.startsWith('[')) {
        const qsizetype end = value.indexOf(']');
        if (end > 1) {
            *host = value.mid(1, end - 1);
            if (end + 1 < value.size() && value.at(end + 1) == ':')
                *port = value.mid(end + 2);
        }
        return;
    }
    if (value.count(':') == 1) {
        const qsizetype colon = value.lastIndexOf(':');
        bool ok = false;
        value.mid(colon + 1).toUShort(&ok);
        if (ok) {
            *host = value.left(colon);
            *port = value.mid(colon + 1);
        }
    }
}

QStringList SshSessionPage::sshArguments() const
{
    QString host, port;
    splitServer(m_profile.server, &host, &port);
    QStringList args;
    if (!port.isEmpty())
        args << QStringLiteral("-p") << port;
    if (!m_profile.username.trimmed().isEmpty())
        args << QStringLiteral("-l") << m_profile.username.trimmed();
    if (m_profile.sshCompression)
        args << QStringLiteral("-C");
    if (m_profile.sshForwardX11)
        args << QStringLiteral("-X");
    if (m_profile.sshStrictHostKeyCheck)
        args << QStringLiteral("-o") << QStringLiteral("StrictHostKeyChecking=yes");
    if (!m_profile.sshProxyCommand.trimmed().isEmpty())
        args << QStringLiteral("-o") << (QStringLiteral("ProxyCommand=") + m_profile.sshProxyCommand.trimmed());
    if (m_profile.sshAuth == 1 && !m_profile.sshPrivateKey.trimmed().isEmpty())
        args << QStringLiteral("-i") << m_profile.sshPrivateKey.trimmed();
    if (!m_profile.sshCertFile.trimmed().isEmpty())
        args << QStringLiteral("-o") << (QStringLiteral("CertificateFile=") + m_profile.sshCertFile.trimmed());
    switch (m_profile.sshAuth) {
    case 0:
        args << QStringLiteral("-o") << QStringLiteral("PreferredAuthentications=password,keyboard-interactive");
        break;
    case 4:
        args << QStringLiteral("-o") << QStringLiteral("GSSAPIAuthentication=yes");
        break;
    case 5:
        args << QStringLiteral("-o") << QStringLiteral("PreferredAuthentications=keyboard-interactive");
        break;
    default:
        break;
    }
    args << host;
    return args;
}
QStringList SshSessionPage::sshEnvironment() const
{
    QStringList env = QProcessEnvironment::systemEnvironment().toStringList();
    const QString askpass = QCoreApplication::applicationDirPath()
        + QStringLiteral("/remmina-qt-askpass");
    if (QFileInfo::exists(askpass)) {
        env << (QStringLiteral("SSH_ASKPASS=") + askpass)
            << QStringLiteral("SSH_ASKPASS_REQUIRE=force")
            << (QStringLiteral("REMMINA_PROFILE_PATH=") + m_profile.filePath);
    }
    return env;
}

void SshSessionPage::startSession()
{
    if (m_running)
        return;
    QString ssh = qEnvironmentVariable("REMMINA_QT_SSH");
    if (ssh.isEmpty())
        ssh = QStandardPaths::findExecutable(QStringLiteral("ssh"));
    if (ssh.isEmpty()) {
        QMessageBox::critical(this, tr("找不到 OpenSSH"), tr("系统中没有找到 ssh 可执行文件。"));
        return;
    }
    if (m_profile.server.trimmed().isEmpty()) {
        QMessageBox::warning(this, tr("缺少服务器"), tr("此连接没有服务器地址。"));
        return;
    }
    m_terminal->setEnvironment(sshEnvironment());
    m_terminal->setShellProgram(ssh);
    m_terminal->setArgs(sshArguments());
    m_terminal->startShellProgram();
    m_running = true;
    emit statusChanged(tr("正在连接 %1…").arg(m_profile.server));
    m_terminal->setFocus();
}

void SshSessionPage::onFinished()
{
    m_running = false;
    emit statusChanged(tr("SSH 会话已结束"));
    emit sessionEnded();
}

void SshSessionPage::reconnect() { startSession(); }
void SshSessionPage::copy() { m_terminal->copyClipboard(); }
void SshSessionPage::paste() { m_terminal->pasteClipboard(); }
void SshSessionPage::find() { m_terminal->toggleShowSearchBar(); }
void SshSessionPage::zoomIn() { m_terminal->zoomIn(); }
void SshSessionPage::zoomOut() { m_terminal->zoomOut(); }

void SshSessionPage::openSftp()
{
#ifdef REMMINA_HAVE_KIO
    auto *window = new SftpWindow(m_profile, this);
    window->show();
    window->raise();
    window->activateWindow();
#else
    QMessageBox::information(this, tr("SFTP 未启用"), tr("当前构建没有启用 KIO SFTP。"));
#endif
}
