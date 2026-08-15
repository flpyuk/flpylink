#include "sshsessionwindow.h"

#include <qtermwidget.h>

#ifdef REMMINA_HAVE_KIO
#include "sftpwindow.h"
#endif

#include <QAction>
#include <QApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFontDatabase>
#include <QKeySequence>
#include <QMenuBar>
#include <QMessageBox>
#include <QShortcut>
#include <QStandardPaths>
#include <QStatusBar>
#include <QUrl>

SshSessionWindow::SshSessionWindow(RemminaProfile profile, QWidget *parent)
    : QMainWindow(parent), m_profile(std::move(profile))
{
    setAttribute(Qt::WA_DeleteOnClose);
    setWindowTitle(m_profile.name.isEmpty() ? m_profile.server : m_profile.name);
    setWindowIcon(QIcon::fromTheme(QStringLiteral("utilities-terminal")));
    resize(1000, 680);
    m_terminal = new QTermWidget(0, this);
    m_terminal->setHistorySize(10000);
    m_terminal->setScrollBarPosition(QTermWidgetInterface::ScrollBarRight);
    m_terminal->setTerminalFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    m_terminal->setBlinkingCursor(true);
    m_terminal->setMargin(4);
    m_terminal->setAutoClose(false);
    if (m_terminal->getAvailableColorSchemes().contains(QStringLiteral("BreezeModified")))
        m_terminal->setColorScheme(QStringLiteral("BreezeModified"));
    setCentralWidget(m_terminal);

    setupMenus();
    connect(m_terminal, &QTermWidget::finished, this, &SshSessionWindow::sessionFinished);
    connect(m_terminal, &QTermWidget::titleChanged, this, [this] {
        const QString title = m_terminal->title().trimmed();
        if (!title.isEmpty())
            setWindowTitle(title + QStringLiteral(" — ") + m_profile.name);
    });
    connect(m_terminal, &QTermWidget::urlActivated, this,
            [](const QUrl &url, bool) { QDesktopServices::openUrl(url); });

    startSession();
}
void SshSessionWindow::setupMenus()
{
    auto *sessionMenu = menuBar()->addMenu(tr("会话(&S)"));
    m_reconnectAction = sessionMenu->addAction(QIcon::fromTheme("view-refresh"), tr("重新连接"));
    m_reconnectAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+R")));
    connect(m_reconnectAction, &QAction::triggered, this, &SshSessionWindow::startSession);

    auto *sftpAction = sessionMenu->addAction(QIcon::fromTheme("folder-remote"), tr("打开 SFTP 文件"));
    sftpAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+F")));
    connect(sftpAction, &QAction::triggered, this, &SshSessionWindow::openSftp);
    sessionMenu->addSeparator();
    auto *closeAction = sessionMenu->addAction(QIcon::fromTheme("window-close"), tr("关闭会话"));
    closeAction->setShortcut(QKeySequence::Close);
    connect(closeAction, &QAction::triggered, this, &QWidget::close);

    auto *editMenu = menuBar()->addMenu(tr("编辑(&E)"));
    auto *copyAction = editMenu->addAction(QIcon::fromTheme("edit-copy"), tr("复制"));
    copyAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+C")));
    connect(copyAction, &QAction::triggered, m_terminal, &QTermWidget::copyClipboard);
    auto *pasteAction = editMenu->addAction(QIcon::fromTheme("edit-paste"), tr("粘贴"));
    pasteAction->setShortcut(QKeySequence(QStringLiteral("Ctrl+Shift+V")));
    connect(pasteAction, &QAction::triggered, m_terminal, &QTermWidget::pasteClipboard);
    editMenu->addSeparator();
    auto *findAction = editMenu->addAction(QIcon::fromTheme("edit-find"), tr("查找…"));
    findAction->setShortcut(QKeySequence::Find);
    connect(findAction, &QAction::triggered, m_terminal, &QTermWidget::toggleShowSearchBar);

    auto *viewMenu = menuBar()->addMenu(tr("视图(&V)"));
    auto *zoomIn = viewMenu->addAction(QIcon::fromTheme("zoom-in"), tr("放大字体"));
    zoomIn->setShortcut(QKeySequence::ZoomIn);
    connect(zoomIn, &QAction::triggered, m_terminal, &QTermWidget::zoomIn);
    auto *zoomOut = viewMenu->addAction(QIcon::fromTheme("zoom-out"), tr("缩小字体"));
    zoomOut->setShortcut(QKeySequence::ZoomOut);
    connect(zoomOut, &QAction::triggered, m_terminal, &QTermWidget::zoomOut);
    viewMenu->addSeparator();
    auto *fullscreen = viewMenu->addAction(QIcon::fromTheme("view-fullscreen"), tr("全屏"));
    fullscreen->setShortcut(Qt::Key_F11);
    connect(fullscreen, &QAction::triggered, this, &SshSessionWindow::toggleFullscreen);
}
void SshSessionWindow::splitServer(const QString &server, QString *host, QString *port)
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
QStringList SshSessionWindow::sshArguments() const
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
void SshSessionWindow::startSession()
{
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

    m_terminal->setShellProgram(ssh);
    m_terminal->setArgs(sshArguments());
    m_terminal->startShellProgram();
    if (m_reconnectAction)
        m_reconnectAction->setEnabled(false);
    statusBar()->showMessage(tr("正在连接 %1…").arg(m_profile.server));
    m_terminal->setFocus();
}
void SshSessionWindow::sessionFinished()
{
    statusBar()->showMessage(tr("SSH 会话已结束"));
    if (m_reconnectAction)
        m_reconnectAction->setEnabled(true);
}

void SshSessionWindow::openSftp()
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

void SshSessionWindow::toggleFullscreen()
{
    if (isFullScreen())
        showNormal();
    else
        showFullScreen();
}
