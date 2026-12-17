#include "profileeditor.h"
#include "profileproxy.h"
#include "protocolhelpers.h"
#include "dialogchrome.h"

#include <QApplication>
#include <QClipboard>
#include <QRegularExpression>
#include <QCheckBox>
#include <QComboBox>
#include <QCoreApplication>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFormLayout>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QProcess>
#include <QProcessEnvironment>
#include <QScrollArea>
#include <QSet>
#include <QSizePolicy>
#include <QTabWidget>
#include <QTimer>
#include <QUrl>
#include <QVBoxLayout>

namespace {
bool profileBool(const ProfileDocument &document, const QString &key, bool fallback = false)
{
    const QString raw = document.value(key).trimmed().toLower();
    if (raw == QStringLiteral("1") || raw == QStringLiteral("true") || raw == QStringLiteral("yes"))
        return true;
    if (raw == QStringLiteral("0") || raw == QStringLiteral("false") || raw == QStringLiteral("no"))
        return false;
    return fallback;
}

void setProfileBool(ProfileDocument &document, const QString &key, bool value)
{
    document.setValue(key, value ? QStringLiteral("1") : QStringLiteral("0"));
}

QString normalizeLabels(const QString &raw)
{
    QStringList result;
    QSet<QString> seen;
    const QStringList parts = raw.split(QLatin1Char(','), Qt::SkipEmptyParts);
    for (const QString &part : parts) {
        const QString label = part.trimmed();
        if (label.isEmpty()) continue;
        const QString key = label.toCaseFolded();
        if (seen.contains(key)) continue;
        seen.insert(key);
        result.append(label);
    }
    return result.join(QLatin1Char(','));
}
} // namespace
ProfileEditor::ProfileEditor(const QString &filePath,
                             const QStringList &groups,
                             QWidget *parent)
    : QDialog(parent), m_originalPath(filePath)
{
    buildUi(groups);
    if (!filePath.isEmpty()) {
        QString error;
        if (!m_document.load(filePath, &error)) {
            QMessageBox::critical(this, tr("无法打开配置"), error);
            QTimer::singleShot(0, this, &QDialog::reject);
            return;
        }
    }
    loadFields();
    loadAdvancedFields();
    m_initiallyRememberedKey = m_rememberKeyPassphrase->isChecked();
    updateProtocolUi();
}

void ProfileEditor::buildUi(const QStringList &groups)
{
    setWindowTitle(m_originalPath.isEmpty() ? tr("新建连接") : tr("编辑连接"));
    setModal(true);
    resize(690, 684);
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 16);
    root->setSpacing(12);
    auto *heading = new QHBoxLayout;
    auto *title = new QLabel(windowTitle(), this);
    QFont headingFont = title->font();
    headingFont.setBold(true);
    headingFont.setPointSizeF(qMax(14.0, headingFont.pointSizeF() * 1.50));
    title->setFont(headingFont);
    heading->addWidget(title);
    heading->addStretch();
    auto *protocolLabel = new QLabel(tr("协议"), this);
    m_protocol = new DialogChrome::Combo(this);
    m_protocol->setObjectName(QStringLiteral("connectionProtocol"));
    m_protocol->setAccessibleName(protocolLabel->text());
    m_protocol->setMinimumContentsLength(9);
    m_protocol->setMinimumHeight(qMax(36, fontMetrics().height() + 12));
    protocolLabel->setBuddy(m_protocol);
    heading->addWidget(protocolLabel);
    heading->addWidget(m_protocol);
    m_protocol->addItem(QStringLiteral("SSH"), QStringLiteral("SSH"));
    m_protocol->addItem(tr("SFTP-Only"), QStringLiteral("SFTP"));
    m_protocol->addItem(QStringLiteral("FTP"), QStringLiteral("FTP"));
    m_protocol->addItem(QStringLiteral("RDP"), QStringLiteral("RDP"));
    m_protocol->addItem(QStringLiteral("VNC"), QStringLiteral("VNC"));
    m_protocol->addItem(QStringLiteral("SPICE"), QStringLiteral("SPICE"));
    using WorkspaceIcons::Glyph;
    for (int i = 0; i < m_protocol->count(); ++i) {
        const auto key = m_protocol->itemData(i).toString();
        const auto glyph = key == QStringLiteral("SSH") ? Glyph::Terminal :
            key == QStringLiteral("SFTP") || key == QStringLiteral("FTP") ? Glyph::Files : Glyph::Desktop;
        m_protocol->setItemIcon(i, WorkspaceIcons::icon(glyph));
    }
    root->addLayout(heading);
    m_protocolHint = new QLabel(this);
    m_protocolHint->setObjectName(QStringLiteral("connectionProtocolHint"));
    m_protocolHint->setWordWrap(true);
    auto *protocolRow = new QHBoxLayout;
    protocolRow->addWidget(m_protocolHint, 1);
    root->addLayout(protocolRow);

    m_tabs = new QTabWidget(this);
    DialogChrome::tabs(m_tabs);
    root->addWidget(m_tabs, 1);
    m_basicScroll = new QScrollArea(m_tabs);
    m_basicScroll->setWidgetResizable(true);
    m_basicScroll->setFrameShape(QFrame::NoFrame);
    // Keep at least one full edit and its label visible at large font sizes,
    // even when an inline validation message wraps on a short display.
    m_basicScroll->setMinimumHeight(qMax(136, fontMetrics().height() * 4));
    auto *basic = new QWidget(m_basicScroll);
    basic->setBackgroundRole(QPalette::Base);
    basic->setForegroundRole(QPalette::Text);
    m_form = new QFormLayout(basic);
    m_form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
    m_form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    m_form->setLabelAlignment(Qt::AlignLeading | Qt::AlignVCenter);
    m_form->setContentsMargins(16, 12, 16, 12);
    m_form->setHorizontalSpacing(18);
    m_form->setVerticalSpacing(8);
    auto section = [basic, this](const QString &text) {
        auto *label = new QLabel(text, basic);
        QFont font = label->font();
        font.setBold(true);
        font.setPointSizeF(qMax(10.0, font.pointSizeF() * 1.14));
        label->setFont(font);
        m_form->addRow(label);
    };

    section(tr("连接目标"));
    m_server = new QLineEdit(basic);
    m_server->setObjectName(QStringLiteral("connectionServer"));
    m_server->setAccessibleName(tr("服务器"));
    m_form->addRow(tr("服务器 *"), m_server);
    m_username = new QLineEdit(basic);
    m_username->setObjectName(QStringLiteral("connectionUsername"));
    m_username->setAccessibleName(tr("用户名"));
    m_form->addRow(tr("用户名"), m_username);
    m_proxyMode = new DialogChrome::Combo(basic);
    m_proxyMode->setObjectName(QStringLiteral("connectionProxyMode"));
    m_proxyMode->addItem(tr("默认（沿用系统或协议设置）"), QStringLiteral(""));
    m_proxyMode->addItem(tr("直连（不使用代理）"), QStringLiteral("direct"));
    m_proxyMode->addItem(QStringLiteral("SOCKS5"), QStringLiteral("socks5"));
    m_proxyMode->addItem(QStringLiteral("HTTP CONNECT"), QStringLiteral("http"));
    m_form->addRow(tr("代理服务器"), m_proxyMode);
    m_proxyAddress = new QLineEdit(basic);
    m_proxyAddress->setObjectName(QStringLiteral("connectionProxyAddress"));
    m_proxyAddress->setPlaceholderText(tr("主机:端口，例如 127.0.0.1:7897（无需认证）"));
    m_form->addRow(tr("代理地址"), m_proxyAddress);
    m_domain = new QLineEdit(basic);
    m_form->addRow(tr("RDP 域"), m_domain);

    m_sshAuth = new DialogChrome::Combo(basic);
    m_sshAuth->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_sshAuth->addItem(tr("密码"), 0);
    m_sshAuth->addItem(tr("SSH 私钥文件"), 1);
    m_sshAuth->addItem(tr("SSH Agent"), 2);
    m_sshAuth->addItem(tr("自动公钥"), 3);
    m_sshAuth->addItem(tr("Kerberos (GSSAPI)"), 4);
    m_sshAuth->addItem(tr("键盘交互"), 5);
    m_form->addRow(tr("SSH 认证"), m_sshAuth);
    m_sshAuth->setObjectName(QStringLiteral("connectionAuthentication"));
    m_sshAuth->setAccessibleName(tr("SSH 认证"));
    m_password = new QLineEdit(basic);
    m_password->setObjectName(QStringLiteral("passwordField"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(m_originalPath.isEmpty()
        ? tr("可选；保存到系统凭据存储")
        : tr("留空保持已保存密码不变；输入新密码可替换"));
    m_form->addRow(tr("密码"), m_password);

    m_password->setAccessibleName(tr("密码"));
    auto *keyRow = new QWidget(basic);
    auto *keyLayout = new QHBoxLayout(keyRow);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    m_privateKey = new QLineEdit(keyRow);
    auto *browse = new QPushButton(tr("浏览…"), keyRow);
    browse->setIcon(WorkspaceIcons::icon(Glyph::Folder));
    DialogChrome::button(browse);
    keyLayout->addWidget(m_privateKey, 1);
    keyLayout->addWidget(browse);
    m_form->addRow(tr("SSH 私钥"), keyRow);

    m_privateKey->setObjectName(QStringLiteral("connectionPrivateKey"));
    m_privateKey->setAccessibleName(tr("SSH 私钥"));
    m_rememberKeyPassphrase = new DialogChrome::Check(tr("记住私钥口令"), basic);
    m_rememberKeyPassphrase->setToolTip(tr("在系统凭据库中记住私钥口令"));
    m_rememberKeyPassphrase->setObjectName(QStringLiteral("rememberKeyPassphrase"));
    m_form->addRow(QString(), m_rememberKeyPassphrase);
    m_keyPassphrase = new QLineEdit(basic);
    m_keyPassphrase->setObjectName(QStringLiteral("keyPassphraseField"));
    m_keyPassphrase->setAccessibleName(tr("私钥口令"));
    m_keyPassphrase->setEchoMode(QLineEdit::Password);
    m_keyPassphrase->setPlaceholderText(m_originalPath.isEmpty()
        ? tr("可留空，连接时按需询问") : tr("留空保留现有口令"));
    m_form->addRow(tr("私钥口令"), m_keyPassphrase);

    auto *spacer = new QWidget(basic);
    spacer->setFixedHeight(2);
    m_form->addRow(spacer);
    section(tr("名称与归类"));
    m_name = new QLineEdit(basic);
    m_name->setObjectName(QStringLiteral("connectionName"));
    m_name->setAccessibleName(tr("连接名称"));
    m_name->setPlaceholderText(tr("例如：开发机"));
    m_form->addRow(tr("名称 *"), m_name);
    m_group = new DialogChrome::Combo(basic);
    m_group->setEditable(true);
    m_group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_group->addItems(groups);
    m_form->addRow(tr("分组"), m_group);

    m_labels = new QLineEdit(basic);
    m_labels->setObjectName(QStringLiteral("labelsField"));
    m_labels->setPlaceholderText(tr("例如：生产, ARM, 重要"));
    m_labels->setToolTip(tr("多个标签用英文逗号分隔；与原版 Remmina 的 labels= 字段兼容"));
    m_form->addRow(tr("标签"), m_labels);

    m_basicScroll->setWidget(basic);
    m_tabs->addTab(m_basicScroll, tr("基本"));
    buildSshTab();
    buildRdpTab();
    m_tabs->setTabIcon(0, WorkspaceIcons::icon(Glyph::Grid));
    m_tabs->setTabIcon(m_sshTabIndex, WorkspaceIcons::icon(Glyph::Terminal));
    m_tabs->setTabIcon(m_rdpTabIndex, WorkspaceIcons::icon(Glyph::Desktop));
    DialogChrome::fields(this);

    m_fieldError = new QLabel(this);
    m_fieldError->setObjectName(QStringLiteral("connectionFieldError"));
    m_fieldError->setWordWrap(true);
    m_fieldError->setTextFormat(Qt::PlainText);
    QFont errorFont = m_fieldError->font();
    errorFont.setBold(true);
    m_fieldError->setFont(errorFont);
    m_fieldError->setStyleSheet(QStringLiteral(
        "QLabel { border-left: 3px solid palette(highlight); background: palette(alternate-base);"
        " padding: 6px 10px; }"));
    m_fieldError->hide();
    root->addWidget(m_fieldError);
    if (m_originalPath.isEmpty()) {
        auto *pasteAddress = new QPushButton(WorkspaceIcons::icon(WorkspaceIcons::Glyph::Copy),
                                             tr("粘贴地址"), this);
        pasteAddress->setObjectName(QStringLiteral("pasteProfileAddress"));
        pasteAddress->setToolTip(tr("只读取本次点击的剪贴板文本。支持 dev@host:2222 或 sftp://dev@host，拒绝带密码或命令的内容。"));
        pasteAddress->setAutoDefault(false);
        DialogChrome::button(pasteAddress);
        protocolRow->addWidget(pasteAddress);
        const auto refresh = [this, pasteAddress] {
            const auto protocol = m_protocol->currentData().toString();
            pasteAddress->setVisible(protocol == QStringLiteral("SSH") || protocol == QStringLiteral("SFTP"));
            pasteAddress->setEnabled(m_server->text().isEmpty() && m_username->text().isEmpty()
                && m_password->text().isEmpty() && m_keyPassphrase->text().isEmpty()
                && m_privateKey->text().isEmpty());
        };
        for (auto *edit : {m_server, m_username, m_password, m_keyPassphrase, m_privateKey})
            connect(edit, &QLineEdit::textChanged, this, refresh);
        connect(m_protocol, &QComboBox::currentIndexChanged, this, refresh);
        connect(pasteAddress, &QPushButton::clicked, this, [this, pasteAddress] {
            if (!pasteAddress->isEnabled() || !pasteAddress->isVisible()) return;
            // Accept only a literal user and host. No commands, URI passwords,
            // options, escapes, quoted input, paths, or implicit connections.
            static const QRegularExpression pattern(QStringLiteral(
                R"(\A(?:((?i:ssh|sftp))://)?([A-Za-z0-9_][A-Za-z0-9_.+-]{0,127})@([A-Za-z0-9][A-Za-z0-9._-]{0,252}|\[[0-9A-Fa-f:.]{2,45}\])(?::([1-9][0-9]{0,4}))?/?\z)"));
            const auto text = QApplication::clipboard()->text().trimmed();
            const auto match = pattern.match(text);
            const auto scheme = match.captured(1).toUpper();
            const auto port = match.captured(4);
            const auto server = match.captured(3) + (port.isEmpty() ? QString() : QLatin1Char(':') + port);
            const auto endpoint = parseRemoteEndpoint(server, 22);
            if (!match.hasMatch() || !endpoint.valid || (!port.isEmpty() && port.toUInt() > 65535))
                return showFieldError(m_server, tr("只接受 用户名@主机:端口 或 ssh://、sftp:// 地址，不含密码、路径和命令。"));
            if (!scheme.isEmpty()) m_protocol->setCurrentIndex(m_protocol->findData(scheme));
            m_server->setText(server);
            m_username->setText(match.captured(2));
            if (m_name->text().isEmpty()) m_name->setText(endpoint.host);
            m_fieldError->hide();
            m_tabs->setCurrentIndex(0);
            m_server->setFocus();
            m_server->selectAll();
        });
        refresh();
    }

    auto *notice = new QLabel(m_originalPath.isEmpty()
        ? tr("密码和口令仅存入系统凭据库。")
        : tr("密码和口令仅存入系统凭据库。留空保留原凭据。"), this);
    notice->setWordWrap(true);
    notice->setTextInteractionFlags(Qt::TextSelectableByMouse);
    auto *bottom = new QHBoxLayout;
    auto *shield = new QLabel(this);
    shield->setPixmap(WorkspaceIcons::icon(Glyph::Shield).pixmap(18, 18));
    bottom->addWidget(shield);
    bottom->addWidget(notice, 1);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    DialogChrome::finish(buttons);
    bottom->addWidget(buttons);
    root->addLayout(bottom);

    connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked,
            this, &ProfileEditor::saveProfile);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    const auto changeMode = [this] {
        // Never carry an unsaved secret over to another protocol or login method.
        m_password->clear();
        m_keyPassphrase->clear();
        m_fieldError->hide();
        updateProtocolUi();
    };
    connect(m_protocol, &QComboBox::currentIndexChanged, this, changeMode);
    connect(m_sshAuth, &QComboBox::currentIndexChanged, this, changeMode);
    connect(m_proxyMode, &QComboBox::currentIndexChanged, this, &ProfileEditor::updateProtocolUi);
    connect(m_proxyAddress, &QLineEdit::textEdited, m_fieldError, &QWidget::hide);
    connect(m_server, &QLineEdit::textEdited, m_fieldError, &QWidget::hide);
    connect(m_name, &QLineEdit::textEdited, m_fieldError, &QWidget::hide);
    connect(m_rememberKeyPassphrase, &QCheckBox::toggled, this, [this](bool remember) {
        if (!remember) m_keyPassphrase->clear();
        updateProtocolUi();
    });
    connect(m_privateKey, &QLineEdit::textChanged, m_keyPassphrase, &QLineEdit::clear);
    connect(browse, &QPushButton::clicked, this, &ProfileEditor::choosePrivateKey);
    m_server->setFocus();
}
void ProfileEditor::buildSshTab()
{
    auto *scroll = new QScrollArea(m_tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *panel = new QWidget(scroll);
    auto *form = new QFormLayout(panel);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->setVerticalSpacing(12);

    m_sshOptions = form;
    form->setRowWrapPolicy(QFormLayout::WrapLongRows);
    auto *compatibility = new QLabel(
        tr("终端命令、后台程序、选中即复制和旧版 ssh-rsa 仅保留兼容设置，不会自动执行命令。"
           "SFTP 由 KIO 连接，不保证采用 OpenSSH 专属选项。"), panel);
    compatibility->setWordWrap(true);
    form->addRow(compatibility);
    auto *certRow = new QWidget(panel);
    auto *certLayout = new QHBoxLayout(certRow);
    certLayout->setContentsMargins(0, 0, 0, 0);
    m_sshCert = new QLineEdit(certRow);
    auto *certBrowse = new QPushButton(tr("浏览…"), certRow);
    certLayout->addWidget(m_sshCert, 1);
    certLayout->addWidget(certBrowse);
    form->addRow(tr("SSH 证书文件"), certRow);

    m_runLine = new QLineEdit(panel);
    m_runLine->setPlaceholderText(tr("连接后在终端中执行的命令"));
    form->addRow(tr("打开命令"), m_runLine);

    m_sshExec = new QLineEdit(panel);
    m_sshExec->setPlaceholderText(tr("启动的后台程序"));
    form->addRow(tr("后台程序"), m_sshExec);

    m_proxyCommand = new QLineEdit(panel);
    m_proxyCommand->setPlaceholderText(tr("例如 ssh -W %h:%p jump-host"));
    form->addRow(tr("ProxyCommand"), m_proxyCommand);

    m_sshCompression = new DialogChrome::Check(tr("启用 SSH 压缩"), panel);
    m_strictHostKey = new DialogChrome::Check(tr("严格检查主机密钥"), panel);
    m_x11Forward = new DialogChrome::Check(tr("启用 X11 转发"), panel);
    m_copyOnSelect = new DialogChrome::Check(tr("选中文本时自动复制"), panel);
    m_allowSshRsa = new DialogChrome::Check(tr("允许 ssh-rsa（不安全，仅兼容旧服务器）"), panel);
    m_sshForgetPassword = new DialogChrome::Check(tr("使用后不记住密码"), panel);
    form->addRow(QString(), m_sshCompression);
    form->addRow(QString(), m_strictHostKey);
    form->addRow(QString(), m_x11Forward);
    form->addRow(QString(), m_copyOnSelect);
    form->addRow(QString(), m_allowSshRsa);
    form->addRow(QString(), m_sshForgetPassword);

    scroll->setWidget(panel);
    m_sshTabIndex = m_tabs->addTab(scroll, tr("SSH"));

    connect(certBrowse, &QPushButton::clicked, this, [this] {
        const QString current = m_sshCert->text().trimmed();
        const QString start = current.isEmpty() ? QDir::homePath() : current;
        const QString path = QFileDialog::getOpenFileName(
            this, tr("选择 SSH 证书"), start, tr("所有文件 (*)"));
        if (!path.isEmpty())
            m_sshCert->setText(path);
    });
}
void ProfileEditor::buildRdpTab()
{
    auto *scroll = new QScrollArea(m_tabs);
    scroll->setWidgetResizable(true);
    scroll->setFrameShape(QFrame::NoFrame);
    auto *panel = new QWidget(scroll);
    auto *form = new QFormLayout(panel);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    form->setVerticalSpacing(12);

    m_rdpResolution = new QLineEdit(panel);
    m_rdpResolution->setPlaceholderText(tr("例如 1920x1080；留空使用 Remmina 默认"));
    form->addRow(tr("分辨率"), m_rdpResolution);

    m_rdpDrive = new QLineEdit(panel);
    m_rdpDrive->setPlaceholderText(tr("例如 Home,/home/user；支持 Remmina drive 语法"));
    form->addRow(tr("共享目录"), m_rdpDrive);

    m_monitorIds = new QLineEdit(panel);
    m_monitorIds->setPlaceholderText(tr("例如 0,1 或 0:270,1:90"));
    form->addRow(tr("显示器 ID"), m_monitorIds);

    m_clientName = new QLineEdit(panel);
    form->addRow(tr("客户端名称"), m_clientName);

    m_gatewayServer = new QLineEdit(panel);
    form->addRow(tr("RD Gateway 服务器"), m_gatewayServer);
    m_gatewayUsername = new QLineEdit(panel);
    form->addRow(tr("RD Gateway 用户名"), m_gatewayUsername);
    m_gatewayDomain = new QLineEdit(panel);
    form->addRow(tr("RD Gateway 域"), m_gatewayDomain);
    m_rdpExec = new QLineEdit(panel);
    form->addRow(tr("启动程序"), m_rdpExec);
    m_rdpExecPath = new QLineEdit(panel);
    form->addRow(tr("启动路径"), m_rdpExecPath);

    m_multimon = new DialogChrome::Check(tr("启用多显示器"), panel);
    m_forceMultimon = new DialogChrome::Check(tr("切换时强制多显示器"), panel);
    m_span = new DialogChrome::Check(tr("跨多个显示器拉伸桌面"), panel);
    m_sharePrinter = new DialogChrome::Check(tr("重定向打印机"), panel);
    m_shareSmartcard = new DialogChrome::Check(tr("重定向智能卡"), panel);
    m_disableClipboard = new DialogChrome::Check(tr("关闭剪贴板同步"), panel);
    m_ignoreCertificate = new DialogChrome::Check(tr("忽略服务器证书错误"), panel);
    m_autoReconnect = new DialogChrome::Check(tr("自动重新连接"), panel);
    m_multitransport = new DialogChrome::Check(tr("启用 UDP Multitransport"), panel);
    m_websockets = new DialogChrome::Check(tr("启用 RD Gateway WebSocket"), panel);
    m_allowEmptyPassword = new DialogChrome::Check(tr("允许发送空密码"), panel);
    m_rdpForgetPassword = new DialogChrome::Check(tr("使用后不记住密码"), panel);

    form->addRow(QString(), m_multimon);
    form->addRow(QString(), m_forceMultimon);
    form->addRow(QString(), m_span);
    form->addRow(QString(), m_sharePrinter);
    form->addRow(QString(), m_shareSmartcard);
    form->addRow(QString(), m_disableClipboard);
    form->addRow(QString(), m_ignoreCertificate);
    form->addRow(QString(), m_autoReconnect);
    form->addRow(QString(), m_multitransport);
    form->addRow(QString(), m_websockets);
    form->addRow(QString(), m_allowEmptyPassword);
    form->addRow(QString(), m_rdpForgetPassword);

    scroll->setWidget(panel);
    m_rdpTabIndex = m_tabs->addTab(scroll, tr("RDP"));
}
void ProfileEditor::loadFields()
{
    m_name->setText(m_document.value(QStringLiteral("name")));
    m_server->setText(m_document.value(QStringLiteral("server")));
    const ProfileProxy route{m_document.value(QStringLiteral("flpylink_proxy"))};
    m_proxyMode->setCurrentIndex(route.custom() ? (route.url().scheme() == "http" ? 3 : 2)
                                                 : (route.value.isEmpty() ? 0 : 1));
    if (route.custom() && route.valid()) m_proxyAddress->setText(route.url().authority());
    m_username->setText(m_document.value(QStringLiteral("username")));
    m_domain->setText(m_document.value(QStringLiteral("domain")));
    m_group->setCurrentText(m_document.value(QStringLiteral("group")));
    m_labels->setText(m_document.value(QStringLiteral("labels")));

    QString protocol = m_document.value(QStringLiteral("protocol"));
    if (protocol.isEmpty())
        protocol = QStringLiteral("SSH");
    int protoIndex = m_protocol->findData(protocol);
    if (protoIndex < 0) {
        m_protocol->addItem(protocol, protocol);
        protoIndex = m_protocol->count() - 1;
    }
    m_protocol->setCurrentIndex(protoIndex);

    bool ok = false;
    const int auth = m_document.value(QStringLiteral("ssh_auth")).toInt(&ok);
    const int authIndex = m_sshAuth->findData(ok ? auth : 0);
    if (authIndex >= 0)
        m_sshAuth->setCurrentIndex(authIndex);
    m_privateKey->setText(m_document.value(QStringLiteral("ssh_privatekey")));
}

void ProfileEditor::loadAdvancedFields()
{
    m_sshCert->setText(m_document.value(QStringLiteral("ssh_certfile")));
    m_runLine->setText(m_document.value(QStringLiteral("run_line")));
    m_sshExec->setText(m_document.value(QStringLiteral("exec")));
    m_proxyCommand->setText(m_document.value(QStringLiteral("ssh_proxycommand")));
    m_sshCompression->setChecked(profileBool(m_document, QStringLiteral("ssh_compression")));
    m_strictHostKey->setChecked(profileBool(m_document, QStringLiteral("ssh_stricthostkeycheck")));
    m_x11Forward->setChecked(profileBool(m_document, QStringLiteral("ssh_forward_x11")));
    m_copyOnSelect->setChecked(profileBool(m_document, QStringLiteral("ssh_copy_on_select")));
    m_allowSshRsa->setChecked(profileBool(m_document, QStringLiteral("ssh_allow_ssh_rsa")));
    m_sshForgetPassword->setChecked(profileBool(m_document, QStringLiteral("disablepasswordstoring")));
    bool savedKeyPassphrase = false;
    if (!m_originalPath.isEmpty() &&
        (m_sshAuth->currentData().toInt() == 1 || m_sshAuth->currentData().toInt() == 3) &&
        !profileBool(m_document, QStringLiteral("remmina_qt_remember_passphrase")) &&
        !m_document.secretMarkerStored(QStringLiteral("ssh_passphrase"))) {
        const QString helper = askpassHelperPath();
        if (QFileInfo::exists(helper)) {
            QProcess check;
            QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
            env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), m_originalPath);
            QByteArray key = QByteArrayLiteral("ssh_passphrase");
            if (m_protocol->currentData().toString() == QStringLiteral("SFTP")) {
                const auto scoped = sftpPassphraseStorageKey(m_privateKey->text());
                if (!scoped.isEmpty()) key = scoped;
            }
            env.insert(QStringLiteral("REMMINA_SECRET_KEY"), QString::fromLatin1(key));
            check.setProcessEnvironment(env);
            check.start(helper, {QStringLiteral("--check")});
            savedKeyPassphrase = check.waitForStarted(2000) &&
                                 check.waitForFinished(3000) &&
                                 check.exitStatus() == QProcess::NormalExit &&
                                 check.exitCode() == 0;
        }
    }
    m_rememberKeyPassphrase->setChecked(
        profileBool(m_document, QStringLiteral("remmina_qt_remember_passphrase")) ||
        m_document.secretMarkerStored(QStringLiteral("ssh_passphrase")) || savedKeyPassphrase);
    m_rdpDrive->setText(m_document.value(QStringLiteral("drive")));
    m_rdpResolution->setText(m_document.value(QStringLiteral("resolution")));
    m_monitorIds->setText(m_document.value(QStringLiteral("monitorids")));
    m_gatewayServer->setText(m_document.value(QStringLiteral("gateway_server")));
    m_gatewayUsername->setText(m_document.value(QStringLiteral("gateway_username")));
    m_gatewayDomain->setText(m_document.value(QStringLiteral("gateway_domain")));
    m_clientName->setText(m_document.value(QStringLiteral("clientname")));
    m_rdpExec->setText(m_document.value(QStringLiteral("exec")));
    m_rdpExecPath->setText(m_document.value(QStringLiteral("execpath")));
    m_multimon->setChecked(profileBool(m_document, QStringLiteral("multimon")));
    m_forceMultimon->setChecked(profileBool(m_document, QStringLiteral("force_multimon")));
    m_span->setChecked(profileBool(m_document, QStringLiteral("span")));
    m_sharePrinter->setChecked(profileBool(m_document, QStringLiteral("shareprinter")));
    m_shareSmartcard->setChecked(profileBool(m_document, QStringLiteral("sharesmartcard")));
    m_disableClipboard->setChecked(profileBool(m_document, QStringLiteral("disableclipboard")));
    m_ignoreCertificate->setChecked(profileBool(m_document, QStringLiteral("cert_ignore")));
    m_autoReconnect->setChecked(!profileBool(m_document, QStringLiteral("disableautoreconnect")));
    m_multitransport->setChecked(profileBool(m_document, QStringLiteral("multitransport")));
    m_websockets->setChecked(profileBool(m_document, QStringLiteral("websockets")));
    m_allowEmptyPassword->setChecked(profileBool(m_document, QStringLiteral("allow_empty_pass")));
    m_rdpForgetPassword->setChecked(profileBool(m_document, QStringLiteral("disablepasswordstoring")));
}

bool ProfileEditor::usesPrivateKey() const
{
    const QString protocol = m_protocol->currentData().toString().toUpper();
    const int auth = m_sshAuth->currentData().toInt();
    return (protocol == QStringLiteral("SSH") || protocol == QStringLiteral("SFTP"))
        && (auth == 1 || auth == 3);
}

bool ProfileEditor::usesPassword() const
{
    const QString protocol = m_protocol->currentData().toString().toUpper();
    const int auth = m_sshAuth->currentData().toInt();
    return (protocol != QStringLiteral("SSH") && protocol != QStringLiteral("SFTP"))
        || auth == 0 || auth == 5;
}

void ProfileEditor::updateProtocolUi()
{
    const QString protocol = m_protocol->currentData().toString().toUpper();
    const bool sftp = protocol == QStringLiteral("SFTP");
    const bool ssh = protocol == QStringLiteral("SSH") || sftp;
    const bool rdp = protocol == QStringLiteral("RDP");
    m_protocolHint->setVisible(true);
#ifdef REMMINA_HAVE_KIO
    m_protocolHint->setText(sftp ? tr("仅浏览和传输文件，不会打开终端。")
                                 : tr("SSH 终端 · Ctrl+Shift+S 打开文件"));
#else
    m_protocolHint->setText(sftp ? tr("仅浏览和传输文件，需要支持 KIO 的版本。")
                                 : tr("打开 SSH 终端。"));
#endif
    if (!ssh) {
        if (protocol == QStringLiteral("FTP")) m_protocolHint->setText(tr("普通 FTP 不加密登录信息和文件。可用时优先选择 SFTP。"));
        else if (rdp) m_protocolHint->setText(tr("连接远程桌面。高级通道和网关功能仍在完善。"));
        else if (protocol == QStringLiteral("VNC")) m_protocolHint->setText(tr("打开 VNC 远程桌面，支持画面、键盘和鼠标。"));
        else m_protocolHint->setText(tr("此协议尚不能在当前客户端中建立会话。"));
    }
    m_server->setPlaceholderText(ssh ? tr("主机名或 IP，可带端口，例如 host:2222 或 [::1]:22")
                                     : tr("主机名或 IP，可带端口"));
    const bool native = ssh || rdp || protocol == "VNC" || protocol == "FTP";
    m_form->setRowVisible(m_proxyMode, native);
    m_form->setRowVisible(m_proxyAddress, native && m_proxyMode->currentIndex() >= 2);
    m_proxyCommand->setEnabled(m_proxyMode->currentIndex() == 0);
    m_proxyCommand->setToolTip(tr("仅在代理服务器选择默认时生效"));
    m_form->setRowVisible(m_domain, rdp);
    m_form->setRowVisible(m_sshAuth, ssh);
    m_form->setRowVisible(m_password, usesPassword());
    m_form->setRowVisible(m_privateKey->parentWidget(), usesPrivateKey());
    m_form->setRowVisible(m_rememberKeyPassphrase, usesPrivateKey());
    m_rememberKeyPassphrase->setEnabled(usesPrivateKey());
    const bool passphrase = usesPrivateKey() && m_rememberKeyPassphrase->isChecked();
    m_keyPassphrase->setEnabled(passphrase);
    m_form->setRowVisible(m_keyPassphrase, passphrase);
    m_sshOptions->setRowVisible(m_sshForgetPassword, usesPassword());
    m_sshOptions->setRowVisible(m_runLine, !sftp);
    m_sshOptions->setRowVisible(m_sshExec, !sftp);
    m_sshOptions->setRowVisible(m_copyOnSelect, !sftp);
    m_sshOptions->setRowVisible(m_x11Forward, !sftp);
    m_tabs->setTabVisible(m_sshTabIndex, ssh);
    m_tabs->setTabVisible(m_rdpTabIndex, rdp);
    if (m_tabs->currentIndex() != 0 && !m_tabs->isTabVisible(m_tabs->currentIndex()))
        m_tabs->setCurrentIndex(0);
}

void ProfileEditor::showFieldError(QWidget *field, const QString &message)
{
    m_tabs->setCurrentIndex(0);
    m_fieldError->setText(message);
    m_fieldError->show();
    field->setFocus();
    m_basicScroll->ensureWidgetVisible(field);
}

void ProfileEditor::choosePrivateKey()
{
    const QString current = m_privateKey->text().trimmed();
    const QString start = current.isEmpty() ? QDir::homePath() : current;
    const QString path = QFileDialog::getOpenFileName(
        this, tr("选择 SSH 私钥"), start, tr("所有文件 (*)"));
    if (!path.isEmpty())
        m_privateKey->setText(path);
}

bool ProfileEditor::updateSecret(const QString &path, const QString &key,
                                 const QString &value, bool remove, QString *error)
{
    const QString helper = askpassHelperPath();
    if (!QFileInfo::exists(helper)) {
        if (error) *error = tr("找不到 FlpyLink 凭据存储 helper：%1").arg(helper);
        return false;
    }

    QProcess process;
    QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
    env.insert(QStringLiteral("REMMINA_PROFILE_PATH"), path);
    env.insert(QStringLiteral("REMMINA_SECRET_KEY"), key);
    process.setProcessEnvironment(env);
    process.start(helper, {remove ? QStringLiteral("--delete") : QStringLiteral("--store")});
    if (!process.waitForStarted(3000)) {
        if (error) *error = process.errorString();
        return false;
    }
    if (!remove) process.write(value.toUtf8());
    process.closeWriteChannel();
    if (!process.waitForFinished(10000) || process.exitCode() != 0) {
        if (error) *error = tr("凭据存储未能更新凭据。\n%1")
            .arg(QString::fromUtf8(process.readAllStandardError()));
        return false;
    }
    return true;
}

void ProfileEditor::saveProfile()
{
    const QString name = m_name->text().trimmed();
    const QString server = m_server->text().trimmed();
    QString protocol = m_protocol->currentData().toString().trimmed();
    if (protocol.isEmpty())
        protocol = m_protocol->currentText().trimmed();
    const QString group = m_group->currentText().trimmed();
    const QString labels = normalizeLabels(m_labels->text());
    const QString username = m_username->text().trimmed();
    const QString newPassword = usesPassword() ? m_password->text() : QString();
    const QString newKeyPassphrase = usesPrivateKey() && m_rememberKeyPassphrase->isChecked()
        ? m_keyPassphrase->text() : QString();
    const QString previousKeyPath = m_document.value(QStringLiteral("ssh_privatekey"));
    const bool nativeSftpKey = protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0 &&
                              m_sshAuth->currentData().toInt() == 1;
    bool forgetPassword = false;

    if (protocol.isEmpty())
        return showFieldError(m_protocol, tr("请选择连接协议。"));
    if (server.isEmpty())
        return showFieldError(m_server, tr("请填写服务器地址。"));
    if ((protocol == QStringLiteral("SSH") || protocol == QStringLiteral("SFTP"))
        && server != m_document.value(QStringLiteral("server"))) {
        // Both existing transports also accept IPv6 literals without a port.
        const bool bareIpv6 = !server.startsWith('[') && server.count(':') > 1;
        const QString address = bareIpv6 ? QStringLiteral("[%1]").arg(server) : server;
        const QUrl endpoint(QStringLiteral("tcp://") + address);
        if (server.contains('@') || !endpoint.path().isEmpty() || endpoint.hasQuery() || endpoint.hasFragment())
            return showFieldError(m_server, tr("只填写服务器和端口，不含协议或路径。用户名请单独填写。"));
        if (!bareIpv6 && (server.count(':') == 1 || server.contains(QStringLiteral("]:")))) {
            bool validPort = false;
            const auto port = server.mid(server.lastIndexOf(':') + 1).toUShort(&validPort);
            if (!validPort || !port)
                return showFieldError(m_server, tr("端口应为 1 至 65535 的整数，例如 host:2222。"));
        }
        if (!parseRemoteEndpoint(address, 22).valid)
            return showFieldError(m_server, tr("请检查主机名或 IP。IPv6 带端口时请写成 [::1]:22。"));
    }
    if (name.isEmpty())
        return showFieldError(m_name, tr("请给连接取一个名称。"));
    QString proxy = m_proxyMode->currentData().toString();
    if (m_proxyMode->currentIndex() >= 2) {
        proxy += QStringLiteral("://") + m_proxyAddress->text().trimmed();
        if (!ProfileProxy{proxy}.valid())
            return showFieldError(m_proxyAddress, tr("请输入代理主机和端口（1–65535），不含协议、账号、密码或路径。"));
    }
    if (proxy != m_document.value(QStringLiteral("flpylink_proxy")) && !m_proxyMode->isHidden())
        m_document.setValue(QStringLiteral("flpylink_proxy"), proxy);
    const QByteArray sftpKey = nativeSftpKey ? sftpPassphraseStorageKey(m_privateKey->text()) : QByteArray{};

    m_document.setValue(QStringLiteral("name"), name);
    m_document.setValue(QStringLiteral("group"), group);
    m_document.setValue(QStringLiteral("labels"), labels);
    m_document.setValue(QStringLiteral("protocol"), protocol);
    m_document.setValue(QStringLiteral("server"), server);
    m_document.setValue(QStringLiteral("username"), username);

    if (protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0 ||
        protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0) {
        m_document.setValue(QStringLiteral("ssh_auth"),
                            QString::number(m_sshAuth->currentData().toInt()));
        if (usesPrivateKey())
            m_document.setValue(QStringLiteral("ssh_privatekey"), m_privateKey->text().trimmed());
        m_document.setValue(QStringLiteral("ssh_certfile"), m_sshCert->text().trimmed());
        m_document.setValue(QStringLiteral("run_line"), m_runLine->text().trimmed());
        m_document.setValue(QStringLiteral("exec"), m_sshExec->text().trimmed());
        m_document.setValue(QStringLiteral("ssh_proxycommand"), m_proxyCommand->text().trimmed());
        setProfileBool(m_document, QStringLiteral("ssh_compression"), m_sshCompression->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_stricthostkeycheck"), m_strictHostKey->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_forward_x11"), m_x11Forward->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_copy_on_select"), m_copyOnSelect->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_allow_ssh_rsa"), m_allowSshRsa->isChecked());
        // Inactive authentication modes retain their existing keyring entries
        // and markers. Hiding an input must never count as a Forget request.
        if (usesPassword()) {
            forgetPassword = m_sshForgetPassword->isChecked();
            setProfileBool(m_document, QStringLiteral("disablepasswordstoring"), forgetPassword);
        }
        if (usesPrivateKey()) {
            setProfileBool(m_document, QStringLiteral("remmina_qt_remember_passphrase"),
                           m_rememberKeyPassphrase->isChecked());
            if (!m_rememberKeyPassphrase->isChecked())
                m_document.setSecretMarker(QStringLiteral("ssh_passphrase"), false);
            else if (!newKeyPassphrase.isEmpty())
                m_document.setSecretMarker(QStringLiteral("ssh_passphrase"), true);
        }
    } else if (protocol.compare(QStringLiteral("RDP"), Qt::CaseInsensitive) == 0) {
        m_document.setValue(QStringLiteral("domain"), m_domain->text().trimmed());
        m_document.setValue(QStringLiteral("drive"), m_rdpDrive->text().trimmed());
        m_document.setValue(QStringLiteral("resolution"), m_rdpResolution->text().trimmed());
        m_document.setValue(QStringLiteral("monitorids"), m_monitorIds->text().trimmed());
        m_document.setValue(QStringLiteral("gateway_server"), m_gatewayServer->text().trimmed());
        m_document.setValue(QStringLiteral("gateway_username"), m_gatewayUsername->text().trimmed());
        m_document.setValue(QStringLiteral("gateway_domain"), m_gatewayDomain->text().trimmed());
        m_document.setValue(QStringLiteral("clientname"), m_clientName->text().trimmed());
        m_document.setValue(QStringLiteral("exec"), m_rdpExec->text().trimmed());
        m_document.setValue(QStringLiteral("execpath"), m_rdpExecPath->text().trimmed());
        setProfileBool(m_document, QStringLiteral("multimon"), m_multimon->isChecked());
        setProfileBool(m_document, QStringLiteral("force_multimon"), m_forceMultimon->isChecked());
        setProfileBool(m_document, QStringLiteral("span"), m_span->isChecked());
        setProfileBool(m_document, QStringLiteral("shareprinter"), m_sharePrinter->isChecked());
        setProfileBool(m_document, QStringLiteral("sharesmartcard"), m_shareSmartcard->isChecked());
        setProfileBool(m_document, QStringLiteral("disableclipboard"), m_disableClipboard->isChecked());
        setProfileBool(m_document, QStringLiteral("cert_ignore"), m_ignoreCertificate->isChecked());
        setProfileBool(m_document, QStringLiteral("disableautoreconnect"), !m_autoReconnect->isChecked());
        setProfileBool(m_document, QStringLiteral("multitransport"), m_multitransport->isChecked());
        setProfileBool(m_document, QStringLiteral("websockets"), m_websockets->isChecked());
        setProfileBool(m_document, QStringLiteral("allow_empty_pass"), m_allowEmptyPassword->isChecked());
        forgetPassword = m_rdpForgetPassword->isChecked();
        setProfileBool(m_document, QStringLiteral("disablepasswordstoring"), forgetPassword);
    }

    if (forgetPassword)
        m_document.setSecretMarker(QStringLiteral("password"), false);
    else if (!newPassword.isEmpty())
        m_document.setSecretMarker(QStringLiteral("password"), true);

    QString error;
    QString target = m_originalPath;
    if (target.isEmpty())
        target = ProfileDocument::uniqueProfilePath(name, protocol);

    if (!m_document.saveAs(target, &error)) {
        QMessageBox::critical(this, tr("保存失败"), error);
        return;
    }

    if ((!newPassword.isEmpty() && !forgetPassword) ||
        (forgetPassword && !m_originalPath.isEmpty())) {
        QString secretError;
        if (!updateSecret(target, QStringLiteral("password"), newPassword,
                          forgetPassword, &secretError)) {
            QMessageBox::warning(this, tr("配置已保存，但密码存储失败"), secretError);
            return;
        }
    }

    if (usesPrivateKey()) {
        const bool remember = m_rememberKeyPassphrase->isChecked();
        if ((!newKeyPassphrase.isEmpty() && remember) ||
            // A missing/timed-out credential lookup is not a request to forget.
            (!remember && m_initiallyRememberedKey && !m_originalPath.isEmpty())) {
            QString secretError;
            bool updated = true;
            if (remember) {
                if (nativeSftpKey && sftpKey.isEmpty()) {
                    secretError = tr("无法读取此 SFTP 配置的私钥，未保存口令。");
                    updated = false;
                } else {
                    updated = updateSecret(target, sftpKey.isEmpty() ? QStringLiteral("ssh_passphrase")
                                                                      : QString::fromLatin1(sftpKey),
                                           newKeyPassphrase, false, &secretError);
                }
            } else {
                updated = updateSecret(target, QStringLiteral("ssh_passphrase"), {}, true, &secretError);
                {
                    // SSH profiles can also open a native SFTP tab, so Forget
                    // clears both legacy SSH and native SFTP passphrases.
                    const QByteArray oldScope = sftpPassphraseStorageKey(previousKeyPath);
                    if (!oldScope.isEmpty()) updated = updateSecret(
                        target, QString::fromLatin1(oldScope), {}, true, &secretError) && updated;
                    if (!sftpKey.isEmpty() && sftpKey != oldScope) updated = updateSecret(
                        target, QString::fromLatin1(sftpKey), {}, true, &secretError) && updated;
                }
            }
            if (!updated) {
                QMessageBox::warning(this, tr("配置已保存，但私钥口令更新失败"), secretError);
                return;
            }
        }
    }
    m_password->clear();
    m_keyPassphrase->clear();
    m_savedPath = target;
    accept();
}