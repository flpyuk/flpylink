#include "profileeditor.h"

#include <QComboBox>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMessageBox>
#include <QPushButton>
#include <QSizePolicy>
#include <QTimer>
#include <QVBoxLayout>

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
    updateProtocolUi();
}void ProfileEditor::buildUi(const QStringList &groups)
{
    setWindowTitle(m_originalPath.isEmpty() ? tr("新建连接") : tr("编辑连接"));
    setModal(true);
    resize(560, 360);

    auto *root = new QVBoxLayout(this);
    m_form = new QFormLayout;
    m_form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);
    m_form->setHorizontalSpacing(18);
    m_form->setVerticalSpacing(12);
    root->addLayout(m_form);

    m_name = new QLineEdit(this);
    m_form->addRow(tr("名称"), m_name);

    m_group = new QComboBox(this);
    m_group->setEditable(true);
    m_group->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_group->addItems(groups);
    m_form->addRow(tr("分组"), m_group);

    m_protocol = new QComboBox(this);
    m_protocol->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_protocol->addItems({QStringLiteral("SSH"), QStringLiteral("RDP"),
                          QStringLiteral("VNC"), QStringLiteral("SPICE")});
    m_form->addRow(tr("协议"), m_protocol);    m_server = new QLineEdit(this);
    m_server->setPlaceholderText(tr("主机名或 IP，可带端口"));
    m_form->addRow(tr("服务器"), m_server);

    m_username = new QLineEdit(this);
    m_form->addRow(tr("用户名"), m_username);

    m_domain = new QLineEdit(this);
    m_form->addRow(tr("RDP 域"), m_domain);

    m_sshAuth = new QComboBox(this);
    m_sshAuth->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Preferred);
    m_sshAuth->addItem(tr("密码"), 0);
    m_sshAuth->addItem(tr("SSH 私钥文件"), 1);
    m_sshAuth->addItem(tr("SSH Agent"), 2);
    m_sshAuth->addItem(tr("自动公钥"), 3);
    m_sshAuth->addItem(tr("Kerberos (GSSAPI)"), 4);
    m_sshAuth->addItem(tr("键盘交互"), 5);
    m_form->addRow(tr("SSH 认证"), m_sshAuth);

    auto *keyRow = new QWidget(this);
    auto *keyLayout = new QHBoxLayout(keyRow);
    keyLayout->setContentsMargins(0, 0, 0, 0);
    m_privateKey = new QLineEdit(keyRow);
    auto *browse = new QPushButton(tr("浏览…"), keyRow);
    keyLayout->addWidget(m_privateKey, 1);
    keyLayout->addWidget(browse);
    m_form->addRow(tr("SSH 私钥"), keyRow);    auto *notice = new QLabel(
        tr("密码和私钥口令不会由 Qt 编辑器解析、显示或修改；现有凭据字段会原样保留。"), this);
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
    connect(browse, &QPushButton::clicked, this, &ProfileEditor::choosePrivateKey);
}

void ProfileEditor::loadFields()
{
    m_name->setText(m_document.value(QStringLiteral("name")));
    m_server->setText(m_document.value(QStringLiteral("server")));
    m_username->setText(m_document.value(QStringLiteral("username")));
    m_domain->setText(m_document.value(QStringLiteral("domain")));    const QString group = m_document.value(QStringLiteral("group"));
    m_group->setCurrentText(group);

    QString protocol = m_document.value(QStringLiteral("protocol"));
    if (protocol.isEmpty())
        protocol = QStringLiteral("SSH");
    int protoIndex = m_protocol->findText(protocol, Qt::MatchFixedString);
    if (protoIndex < 0) {
        m_protocol->addItem(protocol);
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

void ProfileEditor::updateProtocolUi()
{
    const QString protocol = m_protocol->currentText();
    const bool ssh = protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0;
    const bool rdp = protocol.compare(QStringLiteral("RDP"), Qt::CaseInsensitive) == 0;
    m_form->setRowVisible(m_domain, rdp);
    m_form->setRowVisible(m_sshAuth, ssh);
    m_form->setRowVisible(m_privateKey->parentWidget(), ssh);
}void ProfileEditor::choosePrivateKey()
{
    const QString current = m_privateKey->text().trimmed();
    const QString start = current.isEmpty() ? QDir::homePath() : current;
    const QString path = QFileDialog::getOpenFileName(
        this, tr("选择 SSH 私钥"), start, tr("所有文件 (*)"));
    if (!path.isEmpty())
        m_privateKey->setText(path);
}

void ProfileEditor::saveProfile()
{
    const QString name = m_name->text().trimmed();
    const QString server = m_server->text().trimmed();
    const QString protocol = m_protocol->currentText().trimmed();
    const QString group = m_group->currentText().trimmed();
    const QString username = m_username->text().trimmed();

    if (name.isEmpty() || server.isEmpty() || protocol.isEmpty()) {
        QMessageBox::warning(this, tr("缺少必要信息"),
                             tr("名称、服务器和协议不能为空。"));
        return;
    }

    const QStringList values = {name, server, protocol, group, username,
                                m_domain->text(), m_privateKey->text()};
    for (const QString &value : values) {
        if (value.contains('\n') || value.contains('\r')) {
            QMessageBox::warning(this, tr("无效内容"), tr("字段中不能包含换行符。"));
            return;
        }
    }    m_document.setValue(QStringLiteral("name"), name);
    m_document.setValue(QStringLiteral("group"), group);
    m_document.setValue(QStringLiteral("protocol"), protocol);
    m_document.setValue(QStringLiteral("server"), server);
    m_document.setValue(QStringLiteral("username"), username);

    if (protocol.compare(QStringLiteral("SSH"), Qt::CaseInsensitive) == 0) {
        m_document.setValue(QStringLiteral("ssh_auth"),
                            QString::number(m_sshAuth->currentData().toInt()));
        m_document.setValue(QStringLiteral("ssh_privatekey"),
                            m_privateKey->text().trimmed());
    } else if (protocol.compare(QStringLiteral("RDP"), Qt::CaseInsensitive) == 0) {
        m_document.setValue(QStringLiteral("domain"), m_domain->text().trimmed());
    }

    QString error;
    QString target = m_originalPath;
    if (target.isEmpty())
        target = ProfileDocument::uniqueProfilePath(name, protocol);

    if (!m_document.saveAs(target, &error)) {
        QMessageBox::critical(this, tr("保存失败"), error);
        return;
    }

    m_savedPath = target;
    accept();
}