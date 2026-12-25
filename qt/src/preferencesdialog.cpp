#include "runtimebasename.h"
#include "preferencesdialog.h"
#include "dialogchrome.h"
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
#include <QFontDatabase>
#include <QHBoxLayout>
#include <QScrollArea>
#include <QTimer>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QPlainTextEdit>
#include <QSettings>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {
QString mcpCommand()
{
    const auto executable = QFileInfo(QCoreApplication::applicationFilePath()).canonicalFilePath();
    if (executable.isEmpty()) return {};
    const QDir installDir = QFileInfo(executable).dir();
    const QFileInfo gui(installDir.filePath(runtimeBaseName(executable)));
    const QFileInfo helper(installDir.filePath(runtimeBaseName(executable) + QStringLiteral("-mcp")));
    if (!gui.isFile() || !gui.isExecutable() || !helper.isFile() || !helper.isExecutable()
        || gui.canonicalFilePath() != executable || QFileInfo(helper.canonicalFilePath()).dir() != installDir)
        return {};
    // Never advertise a helper directly or use a different installation
    // from PATH. Packaged Linux and macOS launchers are aliases of this GUI.
    // On Arch the private executable is also named flpylink. Try the public
    // launcher first so the client survives changes to the libexec layout.
    for (const auto &relative : {QStringLiteral("../../bin/flpylink"), QStringLiteral("flpylink")}) {
        const QFileInfo branded(QDir::cleanPath(installDir.filePath(relative)));
        if (branded.isExecutable() && branded.canonicalFilePath() == gui.canonicalFilePath())
            return branded.absoluteFilePath();
    }
    return gui.canonicalFilePath();
}

QLabel *heading(const QString &text, QWidget *parent)
{
    auto *caption = new QLabel(text, parent);
    auto font = caption->font();
    font.setBold(true);
    font.setPointSizeF(qMax(11.0, font.pointSizeF() * 1.18));
    caption->setFont(font);
    caption->setWordWrap(true);
    return caption;
}

QWidget *addPage(QTabWidget *tabs, QWidget *page, WorkspaceIcons::Glyph glyph, const QString &title)
{
    auto *scroll = new QScrollArea(tabs);
    scroll->setFrameShape(QFrame::NoFrame);
    scroll->setWidgetResizable(true);
    page->setBackgroundRole(QPalette::Base);
    page->setForegroundRole(QPalette::Text);
    page->layout()->setSpacing(12);
    page->layout()->setContentsMargins(18, 14, 18, 14);
    for (auto *form : page->findChildren<QFormLayout *>()) {
        form->setRowWrapPolicy(QFormLayout::WrapLongRows);
        form->setFieldGrowthPolicy(QFormLayout::AllNonFixedFieldsGrow);
        form->setLabelAlignment(Qt::AlignVCenter | Qt::AlignLeading);
        form->setHorizontalSpacing(18);
        form->setVerticalSpacing(9);
    }
    scroll->setWidget(page);
    tabs->addTab(scroll, WorkspaceIcons::icon(glyph), title);
    return scroll;
}
} // namespace

PreferencesDialog::PreferencesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("FlpyLink 设置"));
    setModal(true);
    resize(700, 548);
    buildUi();

    QString error;
    if (!m_document.load(&error)) {
        QMessageBox::critical(this, tr("无法读取设置"), error);
        return;
    }
    loadValues();
}

void PreferencesDialog::showMcpPage()
{
    m_tabs->setCurrentWidget(m_mcpPage);
}

void PreferencesDialog::buildUi()
{
    using WorkspaceIcons::Glyph;
    auto *root = new QVBoxLayout(this);
    root->setContentsMargins(22, 18, 22, 16);
    root->setSpacing(12);
    m_tabs = new QTabWidget(this);
    DialogChrome::tabs(m_tabs);
    root->addWidget(m_tabs, 1);

    auto *appearance = new QWidget(m_tabs);
    auto *appearanceLayout = new QVBoxLayout(appearance);
    appearanceLayout->addWidget(heading(tr("主窗口"), appearance));
    auto *appearanceForm = new QFormLayout;
    appearanceLayout->addLayout(appearanceForm);

    m_theme = new DialogChrome::Combo(appearance);
    m_theme->addItem(tr("跟随系统"), 0);
    m_theme->addItem(tr("浅色"), 1);
    m_theme->addItem(tr("深色"), 2);
    appearanceForm->addRow(tr("颜色模式"), m_theme);

    m_showSearch = new DialogChrome::Check(tr("显示搜索和协议筛选栏"), appearance);
    m_showToolbar = new DialogChrome::Check(tr("显示主窗口工具栏"), appearance);
    m_rememberView = new DialogChrome::Check(tr("记住主窗口视图模式"), appearance);
    m_showQtTray = new DialogChrome::Check(tr("显示 FlpyLink 托盘图标"), appearance);
    m_showBackendTray = new DialogChrome::Check(tr("显示旧 Remmina 托盘图标"), appearance);
    appearanceLayout->addWidget(m_showSearch);
    appearanceLayout->addWidget(m_showToolbar);
    appearanceLayout->addWidget(m_rememberView);
    appearanceLayout->addWidget(heading(tr("系统托盘"), appearance));
    appearanceLayout->addWidget(m_showQtTray);
    appearanceLayout->addWidget(m_showBackendTray);
    appearanceLayout->addStretch(1);
    addPage(m_tabs, appearance, Glyph::Grid, tr("界面"));

    auto *sessions = new QWidget(m_tabs);
    auto *sessionsLayout = new QVBoxLayout(sessions);
    sessionsLayout->addWidget(heading(tr("连接行为"), sessions));
    m_confirmClose = new DialogChrome::Check(tr("关闭活动连接前确认"), sessions);
    m_startFullscreen = new DialogChrome::Check(tr("新连接默认全屏"), sessions);
    m_fullscreenOnAuto = new DialogChrome::Check(tr("自动分辨率连接进入全屏"), sessions);
    sessionsLayout->addWidget(m_confirmClose);
    sessionsLayout->addWidget(m_startFullscreen);
    sessionsLayout->addWidget(m_fullscreenOnAuto);

    sessionsLayout->addWidget(heading(tr("标签与快捷操作"), sessions));
    auto *sessionForm = new QFormLayout;
    m_tabMode = new DialogChrome::Combo(sessions);
    m_tabMode->addItem(tr("按分组放入同一窗口"), 0);
    m_tabMode->addItem(tr("按协议放入同一窗口"), 1);
    m_tabMode->addItem(tr("所有连接放入同一窗口"), 2);
    m_tabMode->addItem(tr("每个连接独立窗口"), 3);
    sessionForm->addRow(tr("连接标签分组"), m_tabMode);

    m_defaultAction = new DialogChrome::Combo(sessions);
    m_defaultAction->addItem(tr("双击直接连接"), 0);
    m_defaultAction->addItem(tr("双击打开编辑器"), 1);
    sessionForm->addRow(tr("双击连接"), m_defaultAction);
    sessionsLayout->addLayout(sessionForm);
    sessionsLayout->addStretch(1);
    addPage(m_tabs, sessions, Glyph::Terminal, tr("会话"));

    auto *credentials = new QWidget(m_tabs);
    auto *credentialsLayout = new QVBoxLayout(credentials);
    credentialsLayout->addWidget(heading(tr("系统凭据库"), credentials));
    auto *credentialsForm = new QFormLayout;
    m_credentialBackend = new DialogChrome::Combo(credentials);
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

    credentialsLayout->addWidget(heading(tr("可用性检查"), credentials));
    m_credentialStatus = new QLabel(credentials);
    m_credentialStatus->setTextFormat(Qt::PlainText);
    m_credentialStatus->setWordWrap(true);
    m_credentialStatus->setTextInteractionFlags(Qt::TextSelectableByMouse);
    credentialsLayout->addWidget(m_credentialStatus);
    m_refreshCredentialStatus = new QPushButton(tr("重新检测凭据存储"), credentials);
    m_refreshCredentialStatus->setIcon(WorkspaceIcons::icon(Glyph::Refresh));
    m_refreshCredentialStatus->setAutoDefault(false);
    DialogChrome::button(m_refreshCredentialStatus);
    credentialsLayout->addWidget(m_refreshCredentialStatus, 0, Qt::AlignLeft);
    credentialsLayout->addStretch(1);
    addPage(m_tabs, credentials, Glyph::Shield, tr("凭据"));

    auto *ai = new QWidget(m_tabs);
    auto *aiLayout = new QVBoxLayout(ai);
    const auto command = mcpCommand();
    const bool available = !command.isEmpty();
    const QJsonObject entry{{QStringLiteral("command"), command},
                            {QStringLiteral("args"), QJsonArray{QStringLiteral("mcp")}}};
    // Keep the entire stdio entry visible at typical dialog sizes. Let Qt
    // escape the executable path, including quotes and spaces in bundle paths.
    const auto json = available
        ? QStringLiteral("{\n  \"mcpServers\": {\n    \"flpylink\": %1\n  }\n}")
            .arg(QString::fromUtf8(QJsonDocument(entry).toJson(QJsonDocument::Compact)))
        : QString();
    auto *actions = new QHBoxLayout;
    actions->setSpacing(8);
    actions->addStretch();
    const auto addCopyButton = [ai, actions, available](
        const QString &name, const QString &label, const QString &content) {
        auto *button = new QPushButton(WorkspaceIcons::icon(Glyph::Copy), label, ai);
        button->setObjectName(name);
        button->setAutoDefault(false);
        button->setEnabled(available);
        DialogChrome::button(button);
        button->setMinimumWidth(button->sizeHint().width());
        actions->addWidget(button);
        auto *feedback = new QTimer(button);
        feedback->setSingleShot(true);
        connect(feedback, &QTimer::timeout, button, [button, label] { button->setText(label); });
        connect(button, &QPushButton::clicked, ai, [button, content, feedback] {
            QApplication::clipboard()->setText(content);
            button->setText(tr("已复制"));
            feedback->start(2000);
        });
    };
    addCopyButton(QStringLiteral("copyMcpPath"), tr("复制路径"), command);
    addCopyButton(QStringLiteral("copyMcpConfiguration"), tr("复制 JSON"), json);
    auto *aiTitle = new QFormLayout;
    aiTitle->addRow(heading(tr("本地客户端 · stdio"), ai), actions);
    aiLayout->addLayout(aiTitle);
    auto *serverInfo = new QLabel(available
        ? tr("把 JSON 合并到可信客户端的 MCP 配置，保存后重新连接。"
             "若分栏填写，命令用程序路径，参数填 mcp。复制不会启动客户端或导出凭据。")
        : tr("未找到成套安装的 FlpyLink 程序。请重新安装完整软件包，再复制配置。"), ai);
    serverInfo->setObjectName(QStringLiteral("mcpServerStatus"));
    serverInfo->setTextFormat(Qt::PlainText);
    serverInfo->setWordWrap(true);
    serverInfo->setTextInteractionFlags(Qt::TextSelectableByMouse);
    aiLayout->addWidget(serverInfo);
    auto *config = new QPlainTextEdit(ai);
    config->setObjectName(QStringLiteral("remminaMcpConfig"));
    config->setAccessibleName(tr("FlpyLink MCP 配置 JSON"));
    config->setReadOnly(true);
    config->setTabChangesFocus(true);
    auto codeFont = QFontDatabase::systemFont(QFontDatabase::FixedFont);
    if (ai->font().pointSizeF() > codeFont.pointSizeF())
        codeFont.setPointSizeF(ai->font().pointSizeF());
    config->setFont(codeFont);
    config->setStyleSheet(QStringLiteral(
        "QPlainTextEdit { background: palette(alternate-base); border-radius: 8px;"
        " border: 1px solid palette(midlight); padding: 5px 8px; }"
        "QPlainTextEdit:focus { border-color: palette(highlight); }"));
    config->setFixedHeight(qMax(120, config->fontMetrics().lineSpacing() * 6 + 24));
    config->setPlainText(json);
    config->setVisible(available);
    aiLayout->addWidget(config);

    const bool global = QSettings().value(QStringLiteral("ai/globalAccess"), false).toBool();
    auto *policy = heading(global ? tr("FTP/SFTP 标签页 · 当前全局授权") : tr("FTP/SFTP 标签页 · 当前逐页授权"), ai);
    policy->setObjectName(QStringLiteral("mcpFilePolicy"));
    aiLayout->addWidget(policy);
    m_globalAiAccess = new DialogChrome::Check(tr("全局授权 AI 读写根目录 /"), ai);
    m_globalAiAccess->setObjectName(QStringLiteral("globalAiAccess"));
    m_globalAiAccess->setChecked(global);
    aiLayout->addWidget(m_globalAiAccess);
    auto *scope = new QLabel(ai);
    scope->setObjectName(QStringLiteral("mcpFileScope"));
    scope->setWordWrap(true);
    aiLayout->addWidget(scope);
    const auto describeScope = [global, scope, access = m_globalAiAccess](bool enabled) {
        if (enabled) {
            scope->setText(tr("所有已接入的 MCP 客户端均可从本地和远端根目录 / 读写账户可访问的文件，包括隐藏文件。"
                              "适用于现有和新开的标签页，重启后仍有效。"));
        } else if (global) {
            scope->setText(tr("保存后撤销自动授权并停止相关任务。单独授权的标签页不受影响。"));
        } else {
            scope->setText(tr("在文件页选择「文件 → 允许 AI 传输文件…」，确认本地和远端目录。关闭该页即撤销授权。"));
        }
        access->setAccessibleDescription(scope->text());
    };
    describeScope(global);
    connect(m_globalAiAccess, &QCheckBox::toggled, ai, describeScope);
    auto *guide = new QLabel(tr("AI 可用 session_open 打开已保存的 SSH、SFTP、FTP、RDP 和 VNC 连接。"
                                "缺少登录凭据时，你可以在本机核对配置，选择连接或拒绝。"
                                "远程桌面由你操作。此开关不限制 SSH 或 SCP。手动打开的 SSH 默认共享输入，"
                                "可在「活动会话」接管。"), ai);
    guide->setWordWrap(true);
    guide->setStyleSheet(QStringLiteral("QLabel { background: palette(alternate-base);"
                                         " border-left: 3px solid palette(highlight); padding: 7px 10px; }"));
    aiLayout->addWidget(guide);
    aiLayout->addStretch();
    m_mcpPage = addPage(m_tabs, ai, Glyph::Connect, tr("AI / MCP"));
    DialogChrome::fields(this);

    connect(m_refreshCredentialStatus, &QPushButton::clicked,
            this, &PreferencesDialog::refreshCredentialStatus);
    connect(m_credentialBackend, &QComboBox::currentIndexChanged,
            this, &PreferencesDialog::refreshCredentialStatus);

    auto *bottom = new QHBoxLayout;
    auto *shield = new QLabel(this);
    shield->setPixmap(WorkspaceIcons::icon(Glyph::Shield).pixmap(18, 18));
    bottom->addWidget(shield);
    auto *notice = new QLabel(tr("保存不改动密码、主机密钥和协议参数。"), this);
    notice->setObjectName(QStringLiteral("preferenceSaveNotice"));
    notice->setWordWrap(true);
    // Keep a pending change visible beside Save, even after switching pages.
    connect(m_globalAiAccess, &QCheckBox::toggled, notice, [notice, global, original = notice->text()](bool enabled) {
        notice->setText(enabled == global ? original : enabled
            ? tr("保存后将全局授权 FTP/SFTP 标签页")
            : tr("保存后将撤销 FTP/SFTP 自动授权"));
    });
    bottom->addWidget(notice, 1);

    auto *buttons = new QDialogButtonBox(
        QDialogButtonBox::Save | QDialogButtonBox::Cancel, this);
    buttons->button(QDialogButtonBox::Save)->setText(tr("保存"));
    buttons->button(QDialogButtonBox::Cancel)->setText(tr("取消"));
    DialogChrome::finish(buttons);
    bottom->addWidget(buttons);
    root->addLayout(bottom);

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
    m_fullscreenOnAuto->setChecked(m_document.booleanValue(QStringLiteral("fullscreen_on_auto"), true));
    int index = m_tabMode->findData(m_document.integerValue(QStringLiteral("tab_mode"), 0));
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
    m_document.setBoolean(QStringLiteral("hide_toolbar"), !m_showToolbar->isChecked());
    m_document.setBoolean(QStringLiteral("save_view_mode"), m_rememberView->isChecked());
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
    const auto key = QStringLiteral("ai/globalAccess");
    if (frontendSettings.value(key, false).toBool() != m_globalAiAccess->isChecked()) {
        frontendSettings.setValue(key, m_globalAiAccess->isChecked());
        frontendSettings.sync();
        if (frontendSettings.status() != QSettings::NoError) {
            QMessageBox::critical(this, tr("保存设置失败"), tr("无法保存 AI 权限设置。"));
            return;
        }
        emit globalAiAccessChanged(m_globalAiAccess->isChecked());
    }
    accept();
}
