#include "preferencesdialog.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QGroupBox>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSettings>
#include <QTabWidget>
#include <QVBoxLayout>

PreferencesDialog::PreferencesDialog(QWidget *parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Remmina 设置"));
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
    m_showQtTray = new QCheckBox(tr("显示 Remmina Qt 托盘图标"), appearance);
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
    tabs->addTab(sessions, tr("会话"));    auto *notice = new QLabel(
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
    m_confirmClose->setChecked(m_document.booleanValue(QStringLiteral("confirm_close"), true));
    m_startFullscreen->setChecked(m_document.booleanValue(QStringLiteral("start_fullscreen"), false));
    m_fullscreenOnAuto->setChecked(m_document.booleanValue(QStringLiteral("fullscreen_on_auto"), true));    int index = m_tabMode->findData(m_document.integerValue(QStringLiteral("tab_mode"), 0));
    m_tabMode->setCurrentIndex(index >= 0 ? index : 0);
    index = m_defaultAction->findData(m_document.integerValue(QStringLiteral("default_action"), 0));
    m_defaultAction->setCurrentIndex(index >= 0 ? index : 0);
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