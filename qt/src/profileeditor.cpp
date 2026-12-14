#include "profileeditor.h"
#include "protocolhelpers.h"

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
    updateProtocolUi();
}

void ProfileEditor::buildUi(const QStringList &groups)
{
    setWindowTitle(m_originalPath.isEmpty() ? tr("新建连接") : tr("编辑连接"));
    setModal(true);
    resize(700, 650);

    auto *root = new QVBoxLayout(this);
    m_tabs = new QTabWidget(this);
    root->addWidget(m_tabs, 1);

    auto *basic = new QWidget(m_tabs);
    m_form = new QFormLayout(basic);
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_form->setHorizontalSpacing(18);
    m_form->setVerticalSpacing(12);    m_name = new QLineEdit(basic);
    m_form->addRow(tr("名称"), m_name);

    m_group = new QComboBox(basic);
    m_group->setEditable(true);
    m_group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_group->addItems(groups);
    m_form->addRow(tr("分组"), m_group);

    m_labels = new QLineEdit(basic);
    m_labels->setObjectName(QStringLiteral("labelsField"));
    m_labels->setPlaceholderText(tr("例如：生产, ARM, 重要"));
    m_labels->setToolTip(tr("多个标签用英文逗号分隔；与原版 Remmina 的 labels= 字段兼容"));
    m_form->addRow(tr("标签"), m_labels);

    m_protocol = new QComboBox(basic);
    m_protocol->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_protocol->addItem(QStringLiteral("SSH"), QStringLiteral("SSH"));
    m_protocol->addItem(tr("SFTP-Only"), QStringLiteral("SFTP"));
    m_protocol->addItem(QStringLiteral("FTP"), QStringLiteral("FTP"));
    m_protocol->addItem(QStringLiteral("RDP"), QStringLiteral("RDP"));
    m_protocol->addItem(QStringLiteral("VNC"), QStringLiteral("VNC"));
    m_protocol->addItem(QStringLiteral("SPICE"), QStringLiteral("SPICE"));
    m_form->addRow(tr("协议"), m_protocol);

    m_server = new QLineEdit(basic);
    m_server->setPlaceholderText(tr("主机名或 IP，可带端口"));
    m_form->addRow(tr("服务器"), m_server);

    m_username = new QLineEdit(basic);
    m_form->addRow(tr("用户名"), m_username);

    m_password = new QLineEdit(basic);
    m_password->setObjectName(QStringLiteral("passwordField"));
    m_password->setEchoMode(QLineEdit::Password);
    m_password->setPlaceholderText(m_originalPath.isEmpty()
        ? tr("可选；保存到系统凭据存储")
        : tr("留空保持已保存密码不变；输入新密码可替换"));
    m_form->addRow(tr("密码"), m_password);

    m_domain = new QLineEdit(basic);
    m_form->addRow(tr("RDP 域"), m_domain);

    m_sshAuth = new QComboBox(basic);
    m_sshAuth->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_sshAuth->addItem(tr("密码"), 0);
    m_sshAuth->addItem(tr("SSH 私钥文件"), 1);
    m_sshAuth->addItem(tr("SSH Agent"), 2);
    m_sshAuth->addItem(tr("自动公钥"), 3);
    m_sshAuth->addItem(tr("Kerberos (GSSAPI)"), 4);
    m_sshAuth->addItem(tr("键盘交互"), 5);
    m_form->addRow(tr("SSH 认证"), m_sshAuth);
    auto *keyRow = new QWidget(basic);
    auto *keyLayout = new QHBoxLayout(keyRow);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    m_privateKey = new QLineEdit(keyRow);
    auto *browse = new QPushButton(tr("浏览…"), keyRow);
    keyLayout->addWidget(m_privateKey, 1);
    keyLayout->addWidget(browse);
    m_form->addRow(tr("SSH 私钥"), keyRow);

    m_tabs->addTab(basic, tr("基本"));
    buildSshTab();
    buildRdpTab();

    auto *notice = new QLabel(
        tr("密码不会明文写入 .remmina 文件；输入的新密码会保存到设置中选择的凭据存储。留空会保持已有密码不变。私钥口令、网关密码等其他敏感凭据仍不会显示。"),
        this);
    notice->setWordWrap(true);
    notice->setTextInteractionFlags(Qt::TextSelectableByMouse);
    root->addWidget(notice);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    root->addWidget(buttons);

    connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked,
            this, &ProfileEditor::saveProfile);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    connect(m_protocol, &QComboBox::currentTextChanged,
            this, &ProfileEditor::updateProtocolUi);
    connect(m_sshAuth, &QComboBox::currentIndexChanged,
            this, &ProfileEditor::updateProtocolUi);
    connect(m_rememberKeyPassphrase, &QCheckBox::toggled,
            this, &ProfileEditor::updateProtocolUi);
    connect(browse, &QPushButton::clicked, this, &ProfileEditor::choosePrivateKey);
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

    m_keyPassphrase = new QLineEdit(panel);
    m_keyPassphrase->setObjectName(QStringLiteral("keyPassphraseField"));
    m_keyPassphrase->setEchoMode(QLineEdit::Password);
    m_keyPassphrase->setPlaceholderText(tr("仅在记住口令时填写；留空则连接时询问"));
    form->addRow(tr("SSH 私钥口令"), m_keyPassphrase);
    m_rememberKeyPassphrase = new QCheckBox(tr("记住私钥口令（存入系统安全凭据库）"), panel);
    m_rememberKeyPassphrase->setObjectName(QStringLiteral("rememberKeyPassphrase"));
    form->addRow(QString(), m_rememberKeyPassphrase);
    m_sshCompression = new QCheckBox(tr("启用 SSH 压缩"), panel);
    m_strictHostKey = new QCheckBox(tr("严格检查主机密钥"), panel);
    m_x11Forward = new QCheckBox(tr("启用 X11 转发"), panel);
    m_copyOnSelect = new QCheckBox(tr("选中文本时自动复制"), panel);
    m_allowSshRsa = new QCheckBox(tr("允许 ssh-rsa（不安全，仅兼容旧服务器）"), panel);
    m_sshForgetPassword = new QCheckBox(tr("使用后不记住密码"), panel);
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

    m_multimon = new QCheckBox(tr("启用多显示器"), panel);
    m_forceMultimon = new QCheckBox(tr("切换时强制多显示器"), panel);
    m_span = new QCheckBox(tr("跨多个显示器拉伸桌面"), panel);
    m_sharePrinter = new QCheckBox(tr("重定向打印机"), panel);
    m_shareSmartcard = new QCheckBox(tr("重定向智能卡"), panel);
    m_disableClipboard = new QCheckBox(tr("关闭剪贴板同步"), panel);
    m_ignoreCertificate = new QCheckBox(tr("忽略服务器证书错误"), panel);
    m_autoReconnect = new QCheckBox(tr("自动重新连接"), panel);
    m_multitransport = new QCheckBox(tr("启用 UDP Multitransport"), panel);
    m_websockets = new QCheckBox(tr("启用 RD Gateway WebSocket"), panel);
    m_allowEmptyPassword = new QCheckBox(tr("允许发送空密码"), panel);
    m_rdpForgetPassword = new QCheckBox(tr("使用后不记住密码"), panel);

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

void ProfileEditor::updateProtocolUi()
{
    const QString protocol = m_protocol->currentData().toString();
    const bool ssh = protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0 ||
                     protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0;
    const bool rdp = protocol.compare(QStringLiteral("RDP"), Qt::CaseInsensitive) == 0;
    m_form->setRowVisible(m_domain, rdp);
    m_form->setRowVisible(m_sshAuth, ssh);
    m_form->setRowVisible(m_privateKey->parentWidget(), ssh);
    m_tabs->setTabVisible(m_sshTabIndex, ssh);
    const bool usesPrivateKey = ssh && (m_sshAuth->currentData().toInt() == 1 ||
                                        m_sshAuth->currentData().toInt() == 3);
    m_keyPassphrase->setEnabled(usesPrivateKey && m_rememberKeyPassphrase->isChecked());
    m_rememberKeyPassphrase->setEnabled(usesPrivateKey);
    m_tabs->setTabVisible(m_rdpTabIndex, rdp);
    if (m_tabs->currentIndex() != 0 && !m_tabs->isTabVisible(m_tabs->currentIndex()))
        m_tabs->setCurrentIndex(0);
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
    const QString newPassword = m_password->text();
    const QString newKeyPassphrase = m_keyPassphrase->text();
    const QString previousKeyPath = m_document.value(QStringLiteral("ssh_privatekey"));
    const bool nativeSftpKey = protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0 &&
                              m_sshAuth->currentData().toInt() == 1;
    const QByteArray sftpKey = nativeSftpKey ? sftpPassphraseStorageKey(m_privateKey->text()) : QByteArray{};
    bool forgetPassword = false;

    if (name.isEmpty() || server.isEmpty() || protocol.isEmpty()) {
        QMessageBox::warning(this, tr("缺少必要信息"),
                             tr("名称、服务器和协议不能为空。"));
        return;
    }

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
        m_document.setValue(QStringLiteral("ssh_privatekey"),
                            m_privateKey->text().trimmed());
        m_document.setValue(QStringLiteral("ssh_certfile"), m_sshCert->text().trimmed());
        m_document.setValue(QStringLiteral("run_line"), m_runLine->text().trimmed());
        m_document.setValue(QStringLiteral("exec"), m_sshExec->text().trimmed());
        m_document.setValue(QStringLiteral("ssh_proxycommand"), m_proxyCommand->text().trimmed());        setProfileBool(m_document, QStringLiteral("ssh_compression"), m_sshCompression->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_stricthostkeycheck"), m_strictHostKey->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_forward_x11"), m_x11Forward->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_copy_on_select"), m_copyOnSelect->isChecked());
        setProfileBool(m_document, QStringLiteral("ssh_allow_ssh_rsa"), m_allowSshRsa->isChecked());
        forgetPassword = m_sshForgetPassword->isChecked();
        m_document.setValue(QStringLiteral("remmina_qt_remember_passphrase"),
                            m_rememberKeyPassphrase->isChecked() ? QStringLiteral("1") : QStringLiteral("0"));
        if (!m_rememberKeyPassphrase->isChecked())
            m_document.setSecretMarker(QStringLiteral("ssh_passphrase"), false);
        else if (!newKeyPassphrase.isEmpty())
            m_document.setSecretMarker(QStringLiteral("ssh_passphrase"), true);
        setProfileBool(m_document, QStringLiteral("disablepasswordstoring"), forgetPassword);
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

    if (protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0 ||
        protocol.compare(QStringLiteral("SFTP"), Qt::CaseInsensitive) == 0) {
        const bool remember = m_rememberKeyPassphrase->isChecked();
        if ((!newKeyPassphrase.isEmpty() && remember) ||
            (!remember && !m_originalPath.isEmpty())) {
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