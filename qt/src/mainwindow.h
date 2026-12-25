#pragma once

#include <QMainWindow>
#include <QStringList>
#include <QHash>

class QAction;
class QComboBox;
class QHBoxLayout;
class QVBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QModelIndex;
class QListView;
class QPushButton;
class QStackedWidget;
class QToolBar;
class QToolButton;
class QSystemTrayIcon;
class QCloseEvent;
class ProfileFilterModel;
class ProfileModel;
class ConnectionRequests;
struct RemminaProfile;

class MainWindow final : public QMainWindow {
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.remmina.RemminaQt")

public:
    explicit MainWindow(QString backend, QWidget *parent = nullptr);
    bool trayActive() const;

public slots:
    Q_SCRIPTABLE void showMainWindow();
    Q_SCRIPTABLE void connectProfilePath(const QString &path);
    Q_SCRIPTABLE void openSftpProfilePath(const QString &path);
    Q_SCRIPTABLE void createProfile();
    Q_SCRIPTABLE void showPreferences();
    Q_SCRIPTABLE QStringList agentTabList();
    Q_SCRIPTABLE QString agentFileTabOperation(const QString &tabId, const QString &operation,
                                               const QString &argumentsJson);
    Q_SCRIPTABLE QStringList agentSessionList();
    Q_SCRIPTABLE QString agentSessionOpen(const QString &profile);
    Q_SCRIPTABLE QString agentSessionOpenStatus(const QString &requestId);
    Q_SCRIPTABLE QString agentSessionStart(const QString &profile);
    Q_SCRIPTABLE QString agentSessionRead(const QString &sessionId, qlonglong offset);
    Q_SCRIPTABLE bool agentSessionClose(const QString &sessionId);
    Q_SCRIPTABLE bool agentSessionAttach(const QString &sessionId);
    Q_SCRIPTABLE QString agentTaskStart(const QString &kind, const QString &profile);
    Q_SCRIPTABLE void agentTaskFinish(const QString &id);
    Q_SCRIPTABLE QStringList agentTaskList();
    void showSessionManager();
    Q_SCRIPTABLE QString agentSessionView(const QString &sessionId);
    Q_SCRIPTABLE bool agentSessionSend(const QString &sessionId, const QString &text);
    Q_SCRIPTABLE bool agentSessionKey(const QString &sessionId, const QString &key);

protected:
    void closeEvent(QCloseEvent *event) override;

private slots:
    void reloadProfiles();
    void connectSelected();
    void openSftp();
    void editSelected();
    void duplicateSelected();
    void deleteSelected();
    void restoreDeletedProfile();
    void openProfileFolder();
    void showAbout();

private:
    void setupActions(QHBoxLayout *heading, QVBoxLayout *navigation);
    void setupUi();
    void openPreferences(bool mcpPage);
    void applyFilters();
    void clearFilters();
    void updateGroups();
    void updateFavoriteCount();
    void updateStatus();
    void applyPreferences();
    void updateTray(bool enabled);
    void selectProfilePath(const QString &path, bool reveal = true);
    const RemminaProfile *selectedProfile() const;
    void launchBackend(const QStringList &arguments) const;

    QHash<QString, QString> m_agentTasks;
    ConnectionRequests *m_connectionRequests = nullptr;
    QString m_backend;
    ProfileModel *m_model = nullptr;
    ProfileFilterModel *m_proxy = nullptr;
    QListView *m_list = nullptr;
    QListWidget *m_groups = nullptr;
    QListWidget *m_tags = nullptr;
    QWidget *m_searchRow = nullptr;
    QLineEdit *m_search = nullptr;
    QComboBox *m_protocol = nullptr;
    QToolButton *m_viewOptions = nullptr;
    QStackedWidget *m_connectionStack = nullptr;
    QLabel *m_connectionCount = nullptr;
    QLabel *m_emptyHeading = nullptr;
    QLabel *m_emptyConnections = nullptr;
    QPushButton *m_emptyConnectionAction = nullptr;
    bool m_searchHiddenByDefault = false;
    bool m_toolbarEnabled = true;
    QToolBar *m_toolbar = nullptr;
    int m_defaultActionMode = 0;
    QSystemTrayIcon *m_tray = nullptr;

    QAction *m_connectAction = nullptr;
    QAction *m_mcpAction = nullptr;
    QAction *m_sftpAction = nullptr;
    QAction *m_pinAction = nullptr;
    QAction *m_editAction = nullptr;
    QAction *m_duplicateAction = nullptr;
    QAction *m_deleteAction = nullptr;
};
