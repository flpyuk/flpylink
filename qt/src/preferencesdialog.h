#pragma once

#include <QDialog>

#include "preferencesdocument.h"

class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QTabWidget;

class PreferencesDialog final : public QDialog {
    Q_OBJECT

public:
    explicit PreferencesDialog(QWidget *parent = nullptr);
    void showMcpPage();

signals:
    void globalAiAccessChanged(bool enabled);

private slots:
    void savePreferences();
    void refreshCredentialStatus();

private:
    void buildUi();
    void loadValues();
    bool backendIsRunning() const;

    PreferencesDocument m_document;
    QTabWidget *m_tabs = nullptr;
    QWidget *m_mcpPage = nullptr;
    QComboBox *m_theme = nullptr;
    QCheckBox *m_globalAiAccess = nullptr;
    QCheckBox *m_showSearch = nullptr;
    QCheckBox *m_showToolbar = nullptr;
    QCheckBox *m_rememberView = nullptr;
    QCheckBox *m_showQtTray = nullptr;
    QCheckBox *m_showBackendTray = nullptr;
    QCheckBox *m_confirmClose = nullptr;
    QCheckBox *m_startFullscreen = nullptr;
    QCheckBox *m_fullscreenOnAuto = nullptr;
    QComboBox *m_tabMode = nullptr;
    QComboBox *m_defaultAction = nullptr;
    QComboBox *m_credentialBackend = nullptr;
    QLabel *m_credentialStatus = nullptr;
    QPushButton *m_refreshCredentialStatus = nullptr;
};
