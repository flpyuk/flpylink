#include "sshsessionpage.h"
#include "sshagentenvironment.h"

#include <qtermwidget.h>

#include <QApplication>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QMenu>
#include <QMessageBox>
#include <QProcessEnvironment>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

SshSessionPage::SshSessionPage(RemminaProfile profile, QWidget *parent)
    : QWidget(parent), m_profile(std::move(profile))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    QTermWidget::addCustomColorSchemeDir(
        QCoreApplication::applicationDirPath() + QStringLiteral("/color-schemes"));
    m_terminal = new QTermWidget(0, this);
    m_terminal->setKeyBindings(QStringLiteral("default"));
    layout->addWidget(m_terminal);
    m_terminal->setHistorySize(10000);
    m_terminal->setScrollBarPosition(QTermWidgetInterface::ScrollBarRight);
    QFont terminalFont(QStringLiteral("Hack"));
    terminalFont.setStyleHint(QFont::Monospace);
    terminalFont.setFixedPitch(true);
    terminalFont.setPointSize(10);
    m_terminal->setTerminalFont(terminalFont);
    m_terminal->setBlinkingCursor(true);
    m_terminal->setMargin(4);
    m_terminal->setAutoClose(false);
    m_terminal->setColorScheme(QStringLiteral("BreezeModified"));
    QTimer::singleShot(0, m_terminal, [this] {
        m_terminal->setColorScheme(QStringLiteral("BreezeModified"));
        configureTerminalInteraction();
    });

    connect(m_terminal, &QTermWidget::finished, this, &SshSessionPage::onFinished);
    connect(m_terminal, &QTermWidget::titleChanged, this, [this] {
        const QString title = m_terminal->title().trimmed();
        if (!title.isEmpty())
            emit displayTitleChanged(title);
    });
    connect(m_terminal, &QTermWidget::urlActivated, this,
            [](const QUrl &url, bool fromContextMenu) {
        if (fromContextMenu || QApplication::keyboardModifiers().testFlag(Qt::ControlModifier))
            QDesktopServices::openUrl(url);
    });

    startSession();
}

void SshSessionPage::configureTerminalInteraction()
{
    const auto widgets = m_terminal->findChildren<QWidget *>();
    for (QWidget *widget : widgets) {
        const QString className = QString::fromLatin1(widget->metaObject()->className());
        if (!className.contains(QStringLiteral("TerminalDisplay")))
            continue;
        widget->setAcceptDrops(false);
        widget->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(widget, &QWidget::customContextMenuRequested, this,
                [this, widget](const QPoint &pos) { showTerminalContextMenu(widget, pos); });
    }
}

void SshSessionPage::showTerminalContextMenu(QWidget *target, const QPoint &localPos)
{
    QMenu menu(this);
    const QPoint globalPos = target->mapToGlobal(localPos);
    const QPoint terminalPos = m_terminal->mapFromGlobal(globalPos);
    const auto linkActions = m_terminal->filterActions(terminalPos);
    for (QAction *action : linkActions)
        menu.addAction(action);
    if (!linkActions.isEmpty())
        menu.addSeparator();

    auto *copyAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("复制"));
    copyAction->setEnabled(!m_terminal->selectedText().isEmpty());
    connect(copyAction, &QAction::triggered, m_terminal, &QTermWidget::copyClipboard);
    auto *pasteAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-paste")), tr("粘贴"));
    connect(pasteAction, &QAction::triggered, m_terminal, &QTermWidget::pasteClipboard);
    auto *findAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-find")), tr("查找…"));
    connect(findAction, &QAction::triggered, m_terminal, &QTermWidget::toggleShowSearchBar);
    auto *clearAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-clear")), tr("清屏"));
    connect(clearAction, &QAction::triggered, m_terminal, &QTermWidget::clear);

    menu.addSeparator();
    auto *sftpAction = menu.addAction(QIcon::fromTheme(QStringLiteral("folder-remote")), tr("打开 SFTP 文件"));
    connect(sftpAction, &QAction::triggered, this, &SshSessionPage::openSftp);
    auto *reconnectAction = menu.addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), tr("重新连接"));
    connect(reconnectAction, &QAction::triggered, this, &SshSessionPage::reconnect);
    auto *duplicateAction = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-duplicate")), tr("Duplicate Tab"));
    connect(duplicateAction, &QAction::triggered, this, [this] { emit duplicateRequested(m_profile); });
    menu.exec(globalPos);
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
    const QByteArray agentSocket = RemminaQtSshAgent::socketForSshChild();
    if (!agentSocket.isEmpty()) {
        env.removeIf([](const QString &entry) { return entry.startsWith(QStringLiteral("SSH_AUTH_SOCK=")); });
        env << (QStringLiteral("SSH_AUTH_SOCK=") + QString::fromLocal8Bit(agentSocket));
    }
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

void SshSessionPage::reconnect()
{
    // QTermWidget with auto-close disabled intentionally keeps the terminal view
    // after the child process exits, but it does not emit finished().  Do not let
    // the cached running flag block a new OpenSSH process after a disconnect.
    m_running = false;
    startSession();
}
void SshSessionPage::copy() { m_terminal->copyClipboard(); }
void SshSessionPage::paste() { m_terminal->pasteClipboard(); }
void SshSessionPage::find() { m_terminal->toggleShowSearchBar(); }
void SshSessionPage::zoomIn() { m_terminal->zoomIn(); }
void SshSessionPage::zoomOut() { m_terminal->zoomOut(); }
void SshSessionPage::focusTerminal()
{
    if (m_terminal)
        m_terminal->setFocus(Qt::OtherFocusReason);
}

void SshSessionPage::openSftp()
{
    emit sftpRequested(m_profile);
}
