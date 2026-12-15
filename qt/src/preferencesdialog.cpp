#include "preferencesdialog.h"
#include "profileconnection.h"

#include <QApplication>
#include <QClipboard>
#include <QCheckBox>
#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QStandardPaths>
#include <QSettings>
#include <QTabWidget>
#include <QVBoxLayout>

PreferencesDialog::PreferencesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("FlpyLink 设置"));
    setModal(true);
    resize(620, 470);
    buildUi();

    QString error;
    if (!m_document.load(&error)) {
        QMessageBox::critical(this, tr("无法读取设置"), error);
        return;
    }
    loadValues();
}void PreferencesDialog::buildUi()
{
    auto *root = new QVBoxLayout(this);
    auto *tabs = new QTabWidget(this);
    root->addWidget(tabs, 1);

    auto *appearance = new QWidget(tabs);
    auto *appearanceLayout = new QVBoxLayout(appearance);
    auto *appearanceForm = new QFormLayout;
    appearanceLayout->addLayout(appearanceForm);

    m_theme = new QComboBox(appearance);
    m_theme->addItem(tr("跟随 KDE 系统设置"), 0);
    m_theme->addItem(tr("浅色"), 1);
    m_theme->addItem(tr("深色"), 2);
    appearanceForm->addRow(tr("颜色模式"), m_theme);

    m_showSearch = new QCheckBox(tr("显示搜索 / 快速连接栏"), appearance);
    m_showToolbar = new QCheckBox(tr("显示主窗口工具栏"), appearance);
    m_rememberView = new QCheckBox(tr("记住主窗口视图模式"), appearance);
    m_showQtTray = new QCheckBox(tr("显示 FlpyLink 托盘图标"), appearance);
    m_showBackendTray = new QCheckBox(tr("允许旧 Remmina 后端显示自己的托盘图标"), appearance);
    appearanceLayout->addWidget(m_showSearch);
    appearanceLayout->addWidget(m_showToolbar);
    appearanceLayout->addWidget(m_rememberView);
    appearanceLayout->addWidget(m_showQtTray);
    appearanceLayout->addWidget(m_showBackendTray);
    appearanceLayout->addStretch(1);
    tabs->addTab(appearance, tr("界面"));

    auto *sessions = new QWidget(tabs);
    auto *sessionsLayout = new QVBoxLayout(sessions);    m_confirmClose = new QCheckBox(tr("关闭活动连接前确认"), sessions);
    m_startFullscreen = new QCheckBox(tr("新连接默认全屏"), sessions);
    m_fullscreenOnAuto = new QCheckBox(tr("自动分辨率连接进入全屏"), sessions);
    sessionsLayout->addWidget(m_confirmClose);
    sessionsLayout->addWidget(m_startFullscreen);
    sessionsLayout->addWidget(m_fullscreenOnAuto);

    auto *sessionForm = new QFormLayout;
    m_tabMode = new QComboBox(sessions);
    m_tabMode->addItem(tr("按分组放入同一窗口"), 0);
    m_tabMode->addItem(tr("按协议放入同一窗口"), 1);
    m_tabMode->addItem(tr("所有连接放入同一窗口"), 2);
    m_tabMode->addItem(tr("每个连接独立窗口"), 3);
    sessionForm->addRow(tr("连接标签分组"), m_tabMode);

    m_defaultAction = new QComboBox(sessions);
    m_defaultAction->addItem(tr("双击直接连接"), 0);
    m_defaultAction->addItem(tr("双击打开编辑器"), 1);
    sessionForm->addRow(tr("双击连接"), m_defaultAction);
    sessionsLayout->addLayout(sessionForm);
    sessionsLayout->addStretch(1);
    tabs->addTab(sessions, tr("会话"));

    auto *credentials = new QWidget(tabs);
    auto *credentialsLayout = new QVBoxLayout(credentials);
    auto *credentialsForm = new QFormLayout;
    m_credentialBackend = new QComboBox(credentials);
#if defined(Q_OS_MACOS)
    m_credentialBackend->addItem(tr("macOS 钥匙串"), QStringLiteral("auto"));
    m_credentialBackend->setEnabled(false);
#else
    m_credentialBackend->addItem(tr("自动选择（推荐）"), QStringLiteral("auto"));
    m_credentialBackend->addItem(tr("KDE Wallet"), QStringLiteral("kwallet"));
    m_credentialBackend->addItem(tr("GNOME Secret Service"), QStringLiteral("secret-service"));
#endif
    credentialsForm->addRow(tr("密码存储"), m_credentialBackend);
    credentialsLayout->addLayout(credentialsForm);

    auto *credentialHint = new QLabel(
#if defined(Q_OS_MACOS)
        tr("密码与私钥口令保存在 macOS 钥匙串。后台 AI 请求不会弹出解锁对话框。"),
#else
        tr("自动模式会优先使用当前桌面的原生钱包。强制选择某个后端后，FlpyLink 不会静默写入另一个后端。"),
#endif
        credentials);
    credentialHint->setWordWrap(true);
    credentialsLayout->addWidget(credentialHint);

    m_credentialStatus = new QLabel(credentials);
    m_credentialStatus->setWordWrap(true);
    m_credentialStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    credentialsLayout->addWidget(m_credentialStatus);
    m_refreshCredentialStatus = new QPushButton(tr("重新检测凭据存储"), credentials);
    credentialsLayout->addWidget(m_refreshCredentialStatus, 0, Qt::AlignLeft);
    credentialsLayout->addStretch(1);
    tabs->addTab(credentials, tr("凭据"));

    auto *ai = new QWidget(tabs);
    auto *aiLayout = new QVBoxLayout(ai);
    auto *intro = new QLabel(tr("FlpyLink 通过本地 MCP 服务向 AI Agent 提供远程标签页发现、现有终端控制以及获授权文件标签中的 FTP/SFTP 操作。"
                                "服务不会自行开启网络端口，也不会暴露已保存的密码。"), ai);
    intro->setWordWrap(true);
    aiLayout->addWidget(intro);
    aiLayout->addWidget(new QLabel(tr("在支持 MCP stdio 的 AI 客户端中添加以下服务器配置："), ai));
    auto *config = new QPlainTextEdit(ai);
    config->setObjectName(QStringLiteral("remminaMcpConfig"));
    config->setReadOnly(true);
    config->setLineWrapMode(QPlainTextEdit::NoWrap);
    config->setMaximumHeight(145);
    const QFileInfo sourceBinary(QCoreApplication::applicationFilePath());
    const QDir installDir = QFileInfo(sourceBinary.canonicalFilePath()).dir();
    const QString siblingHelper = installDir.filePath(QStringLiteral("remmina-qt-mcp"));
    const QString siblingGui = installDir.filePath(QStringLiteral("remmina-qt"));
    QString mcpPath;
    bool useSubcommand = QFileInfo(siblingGui).isExecutable() && QFileInfo(siblingHelper).isExecutable();
    if (useSubcommand) {
        const QString branded = QStandardPaths::findExecutable(QStringLiteral("flpylink"));
        mcpPath = !branded.isEmpty() && QFileInfo(branded).canonicalFilePath() == QFileInfo(siblingGui).canonicalFilePath()
            ? branded : siblingGui;
    } else {
        mcpPath = QStandardPaths::findExecutable(QStringLiteral("remmina-qt-mcp"));
        if (mcpPath.isEmpty() && QFileInfo(siblingHelper).isExecutable()) mcpPath = siblingHelper;
    }
    const bool available = !mcpPath.isEmpty();
    QJsonObject entry{{QStringLiteral("command"), available ? mcpPath : QStringLiteral("/usr/bin/flpylink")}};
    if (useSubcommand || !available)
        entry.insert(QStringLiteral("args"), QJsonArray{QStringLiteral("mcp")});
    const QJsonObject settings{{QStringLiteral("mcpServers"), QJsonObject{{QStringLiteral("flpylink"), entry}}}};
    config->setPlainText(QString::fromUtf8(QJsonDocument(settings).toJson(QJsonDocument::Indented)));
    aiLayout->addWidget(config);
    auto *copyMcp = new QPushButton(tr("复制 MCP 配置 JSON"), ai);
    copyMcp->setObjectName(QStringLiteral("copyMcpConfiguration"));
    copyMcp->setEnabled(available);
    aiLayout->addWidget(copyMcp, 0, Qt::AlignLeft);
    connect(copyMcp, &QPushButton::clicked, ai, [config] {
        QApplication::clipboard()->setText(config->toPlainText());
    });
    auto *serverInfo = new QLabel(available
        ? tr("已找到 MCP 服务：%1").arg(useSubcommand ? mcpPath + QStringLiteral(" mcp") : mcpPath)
        : tr("未找到 FlpyLink MCP 服务，请确认是否安装了完整的 FlpyLink 软件包。"), ai);
    serverInfo->setObjectName(QStringLiteral("mcpServerStatus"));
    serverInfo->setWordWrap(true);
    serverInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    aiLayout->addWidget(serverInfo);
    auto *guide = new QLabel(tr("配置步骤：① 在 AI 客户端中添加 stdio MCP 服务；② 粘贴配置并保存；"
                                "③ 重新连接或重启 AI 客户端，使其发现工具。"
                                "访问现有 FlpyLink GUI 终端时，AI 客户端应以相同桌面用户及 D-Bus 会话启动。"
                                "这里提供配置说明，不会擅自注册或启动 AI 客户端。"), ai);
    guide->setWordWrap(true);
    aiLayout->addWidget(guide);
    aiLayout->addStretch(1);
    tabs->addTab(ai, tr("AI / MCP"));

    connect(m_refreshCredentialStatus, &QPushButton::clicked,
            this, &PreferencesDialog::refreshCredentialStatus);
    connect(m_credentialBackend, &QComboBox::currentIndexChanged,
            this, &PreferencesDialog::refreshCredentialStatus);

    auto *notice = new QLabel(
        tr("这里只修改经过白名单审核的常用设置。主密码、解锁密码、主机密钥和协议私有参数不会被 Qt 设置页解析或改写。"),
        this);
    notice->setWordWrap(true);
    root->addWidget(notice);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    root->addWidget(buttons);

    connect(buttons->button(QDialogButtonBox::Save), &QPushButton::clicked,
            this, &PreferencesDialog::savePreferences);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
}

void PreferencesDialog::loadValues()
{
    const bool autoTheme = m_document.booleanValue(
        QStringLiteral("dark_theme_auto"), !m_document.contains(QStringLiteral("dark_theme")));
    const bool darkTheme = m_document.booleanValue(QStringLiteral("dark_theme"), false);
    m_theme->setCurrentIndex(autoTheme ? 0 : (darkTheme ? 2 : 1));

    m_showSearch->setChecked(!m_document.booleanValue(QStringLiteral("hide_searchbar"), false));
    m_showToolbar->setChecked(!m_document.booleanValue(QStringLiteral("hide_toolbar"), false));
    m_rememberView->setChecked(m_document.booleanValue(QStringLiteral("save_view_mode"), true));
    QSettings frontendSettings;
    m_showQtTray->setChecked(frontendSettings.value(QStringLiteral("frontend/showTray"), true).toBool());
    m_showBackendTray->setChecked(!m_document.booleanValue(QStringLiteral("disable_tray_icon"), false));
    const QString credentialBackend = frontendSettings.value(
        QStringLiteral("credentials/backend"), QStringLiteral("auto")).toString();
    int credentialIndex = m_credentialBackend->findData(credentialBackend);
    m_credentialBackend->setCurrentIndex(credentialIndex >= 0 ? credentialIndex : 0);
    refreshCredentialStatus();
    m_confirmClose->setChecked(m_document.booleanValue(QStringLiteral("confirm_close"), true));
    m_startFullscreen->setChecked(m_document.booleanValue(QStringLiteral("start_fullscreen"), false));
    m_fullscreenOnAuto->setChecked(m_document.booleanValue(QStringLiteral("fullscreen_on_auto"), true));    int index = m_tabMode->findData(m_document.integerValue(QStringLiteral("tab_mode"), 0));
    m_tabMode->setCurrentIndex(index >= 0 ? index : 0);
    index = m_defaultAction->findData(m_document.integerValue(QStringLiteral("default_action"), 0));
    m_defaultAction->setCurrentIndex(index >= 0 ? index : 0);
}

void PreferencesDialog::refreshCredentialStatus()
{
    if (!m_credentialStatus || !m_credentialBackend)
        return;
    const CredentialStoreStatus status = credentialStoreStatus(
        m_credentialBackend->currentData().toString());
    m_credentialStatus->setText(credentialStoreStatusText(status));
}

bool PreferencesDialog::backendIsRunning() const
{
    auto *iface = QDBusConnection::sessionBus().interface();
    if (!iface)
        return false;
    const auto reply = iface->isServiceRegistered(QStringLiteral("org.remmina.Remmina"));
    return reply.isValid() && reply.value();
}

void PreferencesDialog::savePreferences()
{
    if (backendIsRunning()) {
        const auto answer = QMessageBox::warning(
            this, tr("Remmina 后端正在运行"),
            tr("检测到旧的 Remmina 后端/托盘进程仍在运行。它退出时可能把内存中的旧偏好重新写回设置文件。\n\n"
               "建议先关闭旧 Remmina，再保存这些兼容设置。仍要保存吗？"),
            QMessageBox::Save | QMessageBox::Cancel, QMessageBox::Cancel);
        if (answer != QMessageBox::Save)
            return;
    }

    const int theme = m_theme->currentData().toInt();
    m_document.setBoolean(QStringLiteral("dark_theme_auto"), theme == 0);
    m_document.setBoolean(QStringLiteral("dark_theme"), theme == 2);
    m_document.setBoolean(QStringLiteral("hide_searchbar"), !m_showSearch->isChecked());
    m_document.setBoolean(QStringLiteral("hide_toolbar"), !m_showToolbar->isChecked());    m_document.setBoolean(QStringLiteral("save_view_mode"), m_rememberView->isChecked());
    QSettings frontendSettings;
    frontendSettings.setValue(QStringLiteral("frontend/showTray"), m_showQtTray->isChecked());
    frontendSettings.setValue(QStringLiteral("credentials/backend"),
                              m_credentialBackend->currentData().toString());
    m_document.setBoolean(QStringLiteral("disable_tray_icon"), !m_showBackendTray->isChecked());
    m_document.setBoolean(QStringLiteral("confirm_close"), m_confirmClose->isChecked());
    m_document.setBoolean(QStringLiteral("start_fullscreen"), m_startFullscreen->isChecked());
    m_document.setBoolean(QStringLiteral("fullscreen_on_auto"), m_fullscreenOnAuto->isChecked());
    m_document.setInteger(QStringLiteral("tab_mode"), m_tabMode->currentData().toInt());
    m_document.setInteger(QStringLiteral("default_action"), m_defaultAction->currentData().toInt());

    QString error;
    if (!m_document.save(&error)) {
        QMessageBox::critical(this, tr("保存设置失败"), error);
        return;
    }
    accept();
}