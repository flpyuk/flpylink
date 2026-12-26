#include "sshsessionpage.h"
#include "sshworkspace.h"
#include "profileproxy.h"
#include "sshdirectoryreport.h"
#include "protocolhelpers.h"
#include "sshagentenvironment.h"
#include "workspaceicons.h"
#include "workspacechrome.h"

#include <qtermwidget.h>

#include <QApplication>
#include <QBuffer>
#include <QClipboard>
#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QLocalServer>
#include <QLocalSocket>
#include <QPushButton>
#include <QCoreApplication>
#include <QDesktopServices>
#include <QFileInfo>
#include <QFont>
#include <QFontDatabase>
#include <QHash>
#include <QKeyEvent>
#include <QMenu>
#include <QMessageBox>
#include <QPixmap>
#include <QPointer>
#include <QProcessEnvironment>
#include <QShowEvent>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>
#include <QUuid>

#include <csignal>

SshSessionPage::SshSessionPage(RemminaProfile profile, QWidget *parent,
                               QStringList agentArguments, QStringList agentEnvironment,
                               QString agentExecutable, bool requestedByAgent)
    : QWidget(parent), m_profile(std::move(profile)),
      m_agentSessionId(QStringLiteral("ssh-") + QUuid::createUuid().toString(QUuid::Id128).left(12)),
      m_agentArguments(std::move(agentArguments)), m_agentEnvironment(std::move(agentEnvironment)),
      m_agentExecutable(std::move(agentExecutable))
{
    auto *layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);

    QTermWidget::addCustomColorSchemeDir(
        QCoreApplication::applicationDirPath() + QStringLiteral("/color-schemes"));
    m_terminal = new QTermWidget(0, this);
    m_terminal->setKeyBindings(QStringLiteral("default"));
    m_workspace = new SshWorkspace(m_profile, m_terminal, agentOrigin() || requestedByAgent, this);
    layout->addWidget(m_workspace);
    m_terminal->setHistorySize(10000);
    m_terminal->setScrollBarPosition(QTermWidgetInterface::ScrollBarRight);
    m_appearance = TerminalAppearance::load();
    m_appearance.apply(m_terminal);
    m_terminal->setMargin(6);
    m_terminal->setAutoClose(false);
    QTimer::singleShot(0, m_terminal, [this] {
        m_terminal->setColorScheme(m_appearance.scheme);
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

    if (agentOrigin()) {
        // Agent sessions use validated profile arguments and wallet-only authentication.
        // Keep a bounded, separate output buffer; never drain the terminal emulator.
        connect(m_terminal, &QTermWidget::receivedData, this, [this](const QString &text) {
            constexpr qsizetype cap = 128 * 1024;
            const auto bytes = text.toUtf8();
            m_agentOutputEnd += bytes.size();
            m_agentOutput.append(bytes);
            if (m_agentOutput.size() > cap)
                m_agentOutput.remove(0, m_agentOutput.size() - cap);
        });
        // Seed the terminal's layout before starting SSH. A background tab
        // does not receive resize events until shown; the default 100x30px
        // widget otherwise creates a PTY of just a few columns and rows.
        m_terminal->setMinimumSize(900, 480);
        QPixmap layoutProbe(1, 1);
        render(&layoutProbe, QPoint(), QRegion(QRect(0, 0, 1, 1)));
        setInputOwner(QStringLiteral("mcp"));
        startSession();
        return;
    }

    // Use a user-only local socket to present SSH prompts *inside* FlpyLink.
    // Standalone askpass windows may be denied activation under KDE Wayland.
    // The secret is never placed on argv, disk, or in the child's environment.
    m_askpassServer = new QLocalServer(this);
    m_askpassServer->setSocketOptions(QLocalServer::UserAccessOption);
    m_askpassToken = QUuid::createUuid().toString(QUuid::Id128);
    const QString socketName = QDir(QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation))
        .filePath(QStringLiteral("remmina-qt-askpass-") + m_askpassToken.left(16));
    if (!m_askpassServer->listen(socketName)) {
        emit statusChanged(tr("无法创建 SSH 私钥口令通道，将尝试独立认证窗口"));
        m_askpassServer->deleteLater();
        m_askpassServer = nullptr;
    } else {
        connect(m_askpassServer, &QLocalServer::newConnection,
                this, &SshSessionPage::acceptAskpassConnections);
    }
    startSession();
}

void SshSessionPage::acceptAskpassConnections()
{
    while (m_askpassServer && m_askpassServer->hasPendingConnections()) {
        auto *socket = m_askpassServer->nextPendingConnection();
        socket->setParent(this);
        // Each askpass process sends one short JSON request.
        connect(socket, &QLocalSocket::readyRead, this,
                [this, socket] { readAskpassRequest(socket); });
        connect(socket, &QLocalSocket::disconnected, socket, &QObject::deleteLater);
    }
}

void SshSessionPage::readAskpassRequest(QLocalSocket *socket)
{
    if (socket->property("handled").toBool()) return;
    if (socket->bytesAvailable() > 4096) { socket->disconnectFromServer(); return; }
    const QByteArray bytes = socket->readAll();
    const QJsonDocument doc = QJsonDocument::fromJson(bytes);
    if (!doc.isObject()) { socket->disconnectFromServer(); return; }
    socket->setProperty("handled", true);
    const QJsonObject request = doc.object();
    if (request.value(QStringLiteral("token")).toString() != m_askpassToken || m_askpassDialogOpen) {
        socket->disconnectFromServer();
        return;
    }
    m_askpassDialogOpen = true;
    const QString prompt = request.value(QStringLiteral("prompt")).toString().left(2048);
    const bool keyPassphrase = prompt.contains(QStringLiteral("passphrase"), Qt::CaseInsensitive);
    const bool hostConfirmation = prompt.contains(QStringLiteral("yes/no"), Qt::CaseInsensitive) ||
        prompt.contains(QStringLiteral("authenticity of host"), Qt::CaseInsensitive) ||
        prompt.contains(QStringLiteral("fingerprint"), Qt::CaseInsensitive);

    QDialog dialog(window());
    dialog.setObjectName(QStringLiteral("remminaInWindowAskpassDialog"));
    dialog.setWindowTitle(hostConfirmation ? tr("确认 SSH 主机") :
        keyPassphrase ? tr("FlpyLink · 解锁 SSH 私钥") : tr("FlpyLink · SSH 认证"));
    dialog.setMinimumWidth(430);
    auto *layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(22, 18, 22, 18);
    layout->setSpacing(12);
    auto *title = new QLabel(hostConfirmation ? tr("核对服务器指纹")
        : keyPassphrase ? tr("解锁 SSH 私钥") : tr("SSH 身份验证"), &dialog);
    auto heading = title->font();
    heading.setWeight(QFont::DemiBold);
    if (heading.pointSizeF() > 0) heading.setPointSizeF(heading.pointSizeF() * 1.28);
    title->setFont(heading);
    layout->addWidget(title);
    if (hostConfirmation) {
        auto *hint = new QLabel(tr("请通过可信渠道核对下方指纹。无法确认时，请取消连接。"), &dialog);
        hint->setWordWrap(true);
        layout->addWidget(hint);
    }
    auto *label = new QLabel(prompt, &dialog);
    label->setObjectName(QStringLiteral("sshPrompt"));
    label->setTextInteractionFlags(Qt::TextSelectableByMouse | Qt::TextSelectableByKeyboard);
    if (hostConfirmation) label->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    label->setWordWrap(true);
    label->setTextFormat(Qt::PlainText);
    layout->addWidget(label);
    QLineEdit *secret = nullptr;
    if (!hostConfirmation) {
        secret = new QLineEdit(&dialog);
        secret->setObjectName(QStringLiteral("sshSecretInput"));
        secret->setEchoMode(QLineEdit::Password);
        secret->setPlaceholderText(keyPassphrase ? tr("请输入私钥口令") : tr("请输入认证信息"));
        secret->setAccessibleName(secret->placeholderText());
        layout->addWidget(secret);
    }
    QCheckBox *remember = nullptr;
    if (secret && keyPassphrase && !m_profile.filePath.isEmpty()) {
#if defined(Q_OS_MACOS)
        remember = new QCheckBox(tr("将此私钥口令存到 macOS 钥匙串"), &dialog);
#else
        remember = new QCheckBox(tr("记住此私钥口令（KWallet / Secret Service）"), &dialog);
#endif
        remember->setObjectName(QStringLiteral("rememberKeyPassphrase"));
        layout->addWidget(remember);
    }
    auto *buttons = new QDialogButtonBox(
        hostConfirmation ? QDialogButtonBox::Yes | QDialogButtonBox::No
                         : QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QWidget *initialFocus = secret;
    if (hostConfirmation) {
        auto *yes = buttons->button(QDialogButtonBox::Yes);
        auto *no = buttons->button(QDialogButtonBox::No);
        yes->setText(tr("指纹匹配，继续"));
        yes->setAutoDefault(false);
        no->setText(tr("取消连接"));
        no->setDefault(true);
        initialFocus = no;
    } else {
        buttons->button(QDialogButtonBox::Ok)->setText(tr("继续"));
        buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
        connect(secret, &QLineEdit::returnPressed, &dialog, &QDialog::accept);
    }
    initialFocus->setFocus();
    QTimer::singleShot(0, &dialog, [&dialog, initialFocus] {
        dialog.raise();
        dialog.activateWindow();
        initialFocus->setFocus();
    });
    const QPointer<QLocalSocket> channel(socket);
    connect(socket, &QLocalSocket::disconnected, &dialog, &QDialog::reject);
    const bool accepted = dialog.exec() == QDialog::Accepted;
    const QByteArray value = !accepted ? QByteArray{} :
        (hostConfirmation ? QByteArrayLiteral("yes") : secret->text().toUtf8());
    QJsonObject response{{QStringLiteral("accepted"), accepted},
                         {QStringLiteral("value"), QString::fromLatin1(value.toBase64())},
                         {QStringLiteral("remember"), remember && remember->isChecked() && accepted}};
    if (channel && channel->state() == QLocalSocket::ConnectedState) {
        channel->write(QJsonDocument(response).toJson(QJsonDocument::Compact));
        channel->flush();
        channel->disconnectFromServer();
    }
    if (secret) secret->clear();
    m_askpassDialogOpen = false;
}

void SshSessionPage::configureTerminalInteraction()
{
    for (auto *bar : m_terminal->findChildren<QScrollBar *>())
        WorkspaceChrome::scrollBar(bar);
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
    pasteAction->setEnabled(m_inputOwner != QStringLiteral("mcp"));
    connect(pasteAction, &QAction::triggered, this, &SshSessionPage::paste);
    auto *findAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-find")), tr("查找…"));
    connect(findAction, &QAction::triggered, m_terminal, &QTermWidget::toggleShowSearchBar);
    auto *clearAction = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-clear")), tr("清屏"));
    connect(clearAction, &QAction::triggered, m_terminal, &QTermWidget::clear);
    auto *appearance = menu.addAction(WorkspaceIcons::icon(WorkspaceIcons::Glyph::Settings),
                                      tr("终端外观…"));
    connect(appearance, &QAction::triggered, this, &SshSessionPage::editAppearance);

    menu.addSeparator();
    auto *sftpAction = menu.addAction(QIcon::fromTheme(QStringLiteral("folder-remote")), tr("打开 SFTP 文件"));
    connect(sftpAction, &QAction::triggered, this, &SshSessionPage::openSftp);
    auto *reconnectAction = menu.addAction(QIcon::fromTheme(QStringLiteral("view-refresh")), tr("重新连接"));
    connect(reconnectAction, &QAction::triggered, this, &SshSessionPage::reconnect);
    auto *duplicateAction = menu.addAction(QIcon::fromTheme(QStringLiteral("tab-duplicate")), tr("克隆会话"));
    connect(duplicateAction, &QAction::triggered, this, [this] { emit duplicateRequested(m_profile); });
    menu.addSeparator();
    auto *agentId = menu.addAction(QIcon::fromTheme(QStringLiteral("edit-copy")), tr("复制 AI 会话 ID"));
    connect(agentId, &QAction::triggered, this, [this] {
        QApplication::clipboard()->setText(m_agentSessionId);
        emit statusChanged(tr("已复制 AI 会话 ID：%1").arg(m_agentSessionId));
    });
    menu.exec(globalPos);
}

QString SshSessionPage::displayName() const
{
    return m_profile.name.isEmpty() ? m_profile.server : m_profile.name;
}

QString SshSessionPage::visibleTerminalText() const
{
    if (!m_terminal) return {};
    const int historyLines = qMax(0, m_terminal->historyLinesCount());
    QBuffer buffer;
    if (!buffer.open(QIODevice::WriteOnly)) return {};
    m_terminal->saveHistory(&buffer);
    QStringList lines = QString::fromUtf8(buffer.data()).split(QLatin1Char('\n'), Qt::KeepEmptyParts);

    // QTermWidget serializes scrollback followed by the complete current screen.
    // Remove exactly the scrollback prefix; taking only the last screenLinesCount()
    // entries can drop visible rows because saveHistory() also serializes trailing
    // blank cells/rows.
    if (historyLines > 0)
        lines = lines.mid(qMin(historyLines, lines.size()));
    while (!lines.isEmpty() && lines.constLast().trimmed().isEmpty())
        lines.removeLast();
    return lines.join(QLatin1Char('\n'));
}

bool SshSessionPage::agentSessionRunning() const
{
    return m_terminal && m_terminal->getShellPID() > 0;
}

void SshSessionPage::watchDirectoryReports(bool enabled)
{
    if (m_directoryReports) {
        disconnect(m_directoryReports);
        m_directoryReports = {};
        emit directoryReportsStopped();
    }
    if (!enabled || agentOrigin() || !agentSessionRunning() || m_directorySourceId.isEmpty() ||
        m_inputOwner == QStringLiteral("mcp"))
        return;

    QString host, port;
    splitServer(m_profile.server, &host, &port);
    // QTermWidget::currentDirectoryChanged may report the *local* process
    // directory. Only consume framed reports from this specific terminal.
    m_directoryReports = connect(m_terminal, &QTermWidget::receivedData, this,
        [this, parser = SshDirectoryReport(host)](const QString &chunk) mutable {
            if (const auto path = parser.feed(chunk)) emit directoryReported(*path);
        });
}

void SshSessionPage::setInputOwner(const QString &owner)
{
    if (owner != QStringLiteral("user") && owner != QStringLiteral("mcp") &&
        owner != QStringLiteral("shared")) return;
    if (m_inputOwner != owner) watchDirectoryReports(false);
    m_inputOwner = owner;
    // QTermWidget has no portable read-only API across supported versions.
    // Disable local keyboard/paste/mouse delivery while MCP owns input;
    // direct programmatic terminal methods remain available to MCP.
    m_terminal->setEnabled(owner != QStringLiteral("mcp"));
    emit statusChanged(tr("输入控制：%1").arg(owner == QStringLiteral("user") ? tr("用户") :
        owner == QStringLiteral("mcp") ? tr("AI") : tr("共享")));
}

QJsonObject SshSessionPage::agentOutputSince(qint64 offset) const
{
    if (!agentOrigin()) return {{QStringLiteral("error"), QStringLiteral("Raw output is available only for MCP-origin sessions; use session_view for GUI-origin sessions")}};
    const qint64 start = m_agentOutputEnd - m_agentOutput.size();
    const bool lost = offset < start || offset > m_agentOutputEnd;
    const qint64 pos = qBound(start, offset, m_agentOutputEnd);
    const QString output = QString::fromUtf8(m_agentOutput.mid(qsizetype(pos - start)));
    return {{QStringLiteral("state"), agentSessionRunning() ? QStringLiteral("running") : QStringLiteral("ended")},
            {QStringLiteral("exit_code"), -1}, {QStringLiteral("next_offset"), m_agentOutputEnd},
            {QStringLiteral("output"), output}, {QStringLiteral("output_lost"), lost}};
}

bool SshSessionPage::sendAgentText(const QString &text)
{
    if (!agentSessionRunning() || m_inputOwner == QStringLiteral("user")) return false;
    m_terminal->sendText(text);
    return true;
}

bool SshSessionPage::sendAgentKey(const QString &keyName)
{
    if (!agentSessionRunning() || m_inputOwner == QStringLiteral("user")) return false;
    QString name = keyName.trimmed();
    Qt::KeyboardModifiers modifiers = Qt::NoModifier;
    while (true) {
        if (name.startsWith(QStringLiteral("Ctrl+"), Qt::CaseInsensitive)) {
            modifiers |= Qt::ControlModifier; name.remove(0, 5); continue;
        }
        if (name.startsWith(QStringLiteral("Alt+"), Qt::CaseInsensitive)) {
            modifiers |= Qt::AltModifier; name.remove(0, 4); continue;
        }
        if (name.startsWith(QStringLiteral("Shift+"), Qt::CaseInsensitive)) {
            modifiers |= Qt::ShiftModifier; name.remove(0, 6); continue;
        }
        break;
    }

    static const QHash<QString, int> namedKeys = {
        {QStringLiteral("enter"), Qt::Key_Return}, {QStringLiteral("return"), Qt::Key_Return},
        {QStringLiteral("escape"), Qt::Key_Escape}, {QStringLiteral("esc"), Qt::Key_Escape},
        {QStringLiteral("tab"), Qt::Key_Tab}, {QStringLiteral("backspace"), Qt::Key_Backspace},
        {QStringLiteral("delete"), Qt::Key_Delete}, {QStringLiteral("insert"), Qt::Key_Insert},
        {QStringLiteral("up"), Qt::Key_Up}, {QStringLiteral("down"), Qt::Key_Down},
        {QStringLiteral("left"), Qt::Key_Left}, {QStringLiteral("right"), Qt::Key_Right},
        {QStringLiteral("home"), Qt::Key_Home}, {QStringLiteral("end"), Qt::Key_End},
        {QStringLiteral("pageup"), Qt::Key_PageUp}, {QStringLiteral("pagedown"), Qt::Key_PageDown},
        {QStringLiteral("space"), Qt::Key_Space}
    };
    int qtKey = namedKeys.value(name.toLower(), 0);
    if (!qtKey && name.size() >= 2 && name.at(0).toLower() == QLatin1Char('f')) {
        bool ok = false;
        const int n = name.mid(1).toInt(&ok);
        if (ok && n >= 1 && n <= 35) qtKey = Qt::Key_F1 + n - 1;
    }
    QString text;
    if (!qtKey && name.size() == 1) {
        text = name;
        qtKey = name.at(0).toUpper().unicode();
    }
    if (!qtKey) return false;
    QKeyEvent press(QEvent::KeyPress, qtKey, modifiers, text);
    m_terminal->sendKeyEvent(&press);
    return true;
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
    const auto proxy = ProfileProxy{m_profile.proxy}.sshCommand(m_profile.server, m_profile.sshProxyCommand);
    if (!proxy.isEmpty())
        args << QStringLiteral("-o") << (QStringLiteral("ProxyCommand=") + proxy);
    if (m_profile.sshAuth == 1 && !m_profile.sshPrivateKey.trimmed().isEmpty()) {
        args << QStringLiteral("-i") << m_profile.sshPrivateKey.trimmed();
        if (RemminaQtSshAgent::hasPrivateAgent()) {
            // Unlock the key once via our GUI askpass and retain the decrypted
            // signing capability in the per-application agent until GUI exit.
            // IdentitiesOnly prevents trying unrelated keys first.
            args << QStringLiteral("-o") << QStringLiteral("AddKeysToAgent=yes")
                 << QStringLiteral("-o") << QStringLiteral("IdentitiesOnly=yes");
        }
    }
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
    const QByteArray agentSocket = RemminaQtSshAgent::socketForSshChild(m_profile.sshAuth);
    env.removeIf([](const QString &entry) { return entry.startsWith(QStringLiteral("SSH_AUTH_SOCK=")); });
    if (!agentSocket.isEmpty())
        env << (QStringLiteral("SSH_AUTH_SOCK=") + QString::fromLocal8Bit(agentSocket));
    const QString askpass = askpassHelperPath();
    if (QFileInfo::exists(askpass)) {
        env << (QStringLiteral("SSH_ASKPASS=") + askpass)
            << QStringLiteral("SSH_ASKPASS_REQUIRE=force")
            << (QStringLiteral("REMMINA_PROFILE_PATH=") + m_profile.filePath);
        if (m_askpassServer && m_askpassServer->isListening())
            env << (QStringLiteral("REMMINA_QT_ASKPASS_SOCKET=") + m_askpassServer->fullServerName())
                << (QStringLiteral("REMMINA_QT_ASKPASS_TOKEN=") + m_askpassToken);
    }
    return env;
}

void SshSessionPage::closeSessionAsync()
{
    m_workspace->stopMaster();
    const int pid = m_terminal->getShellPID();
    if (pid <= 0) {
        deleteLater();
        return;
    }
    // Old QTermWidget deletes the emulator before waiting for its PTY
    // process. Reaping a live child from that destructor can deliver output
    // to the freed emulator. Retire this already-hidden tab only after Qt
    // has observed the end of the actual OpenSSH child we started.
    ::kill(pid, SIGHUP);
    auto *reaper = new QTimer(this);
    reaper->setInterval(25);
    connect(reaper, &QTimer::timeout, this, [this, reaper, pid, ticks = 0]() mutable {
        if (m_terminal->getShellPID() != pid) {
            reaper->stop();
            deleteLater();
        } else if (++ticks == 20) {
            ::kill(pid, SIGKILL);
        }
    });
    reaper->start();
}

void SshSessionPage::showEvent(QShowEvent *event)
{
    QWidget::showEvent(event);
    if (agentOrigin()) m_terminal->setMinimumSize(0, 0);
}

void SshSessionPage::startSession()
{
    if (m_running)
        return;
    if (agentOrigin()) {
        m_terminal->setEnvironment(m_agentEnvironment);
        m_terminal->setShellProgram(m_agentExecutable);
        m_terminal->setArgs(m_workspace->startMaster() + m_agentArguments);
        m_terminal->startShellProgram();
        m_running = true;
        emit statusChanged(tr("AI 正在连接 %1…").arg(m_profile.server));
        return;
    }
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
    m_directorySourceId = QUuid::createUuid().toString(QUuid::Id128);
    m_terminal->setEnvironment(sshEnvironment());
    m_terminal->setShellProgram(ssh);
    m_terminal->setArgs(m_workspace->startMaster() + sshArguments());
    m_terminal->startShellProgram();
    m_running = true;
    emit statusChanged(tr("正在连接 %1…").arg(m_profile.server));
    m_terminal->setFocus();
}

void SshSessionPage::onFinished()
{
    m_workspace->stopMaster();
    m_running = false;
    m_directorySourceId.clear();
    watchDirectoryReports(false);
    emit statusChanged(tr("SSH 会话已结束"));
    emit sessionEnded();
}

void SshSessionPage::reconnect()
{
    if (agentSessionRunning()) {
        emit statusChanged(tr("SSH 仍在运行，请先断开后再连接。"));
        return;
    }
    // QTermWidget with auto-close disabled intentionally keeps the terminal view
    // after the child process exits, but it does not emit finished().  Do not let
    // the cached running flag block a new OpenSSH process after a disconnect.
    m_running = false;
    m_directorySourceId.clear();
    watchDirectoryReports(false);
    startSession();
}
void SshSessionPage::copy() { m_terminal->copyClipboard(); }
void SshSessionPage::paste() { if (m_inputOwner != QStringLiteral("mcp")) m_terminal->pasteClipboard(); }
void SshSessionPage::find() { m_terminal->toggleShowSearchBar(); }
void SshSessionPage::zoomIn() { m_terminal->zoomIn(); }
void SshSessionPage::zoomOut() { m_terminal->zoomOut(); }
void SshSessionPage::resetZoom() { m_terminal->setTerminalFont(m_appearance.font()); }

void SshSessionPage::editAppearance()
{
    if (auto *open = findChild<QDialog *>(QStringLiteral("terminalAppearanceDialog"))) {
        open->raise();
        open->activateWindow();
        return;
    }
    auto *dialog = new TerminalAppearanceDialog(m_appearance, this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    connect(dialog, &QDialog::accepted, this, [this, dialog] {
        m_appearance = dialog->selection();
        m_appearance.apply(m_terminal);
        if (dialog->useAsDefault()) m_appearance.save();
    });
    dialog->open();
}
void SshSessionPage::focusTerminal()
{
    if (m_terminal)
        m_terminal->setFocus(Qt::OtherFocusReason);
}

void SshSessionPage::openSftp()
{
    emit sftpRequested(m_profile);
}
