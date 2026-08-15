#pragma once

#include <QMainWindow>

class QAction;
class QLabel;
class QLineEdit;
class QListWidget;
class QModelIndex;
class QTableView;
class QToolBar;
class ProfileFilterModel;
class ProfileModel;
struct RemminaProfile;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QString backend, QWidget *parent = nullptr);
    void openSftpProfilePath(const QString &path);

private slots:
    void reloadProfiles();
    void connectSelected();
    void openSftp();
    void editSelected();
    void duplicateSelected();
    void deleteSelected();
    void createProfile();
    void openProfileFolder();
    void showAbout();
    void showPreferences();

private:
    void setupActions();
    void setupUi();
    void updateGroups();
    void updateStatus();
    void applyPreferences();
    void selectProfilePath(const QString &path);
    const RemminaProfile *selectedProfile() const;
    void launchBackend(const QStringList &arguments) const;

    QString m_backend;
    ProfileModel *m_model = nullptr;
    ProfileFilterModel *m_proxy = nullptr;
    QTableView *m_table = nullptr;
    QListWidget *m_groups = nullptr;
    QLineEdit *m_search = nullptr;
    QLabel *m_menuStatus = nullptr;
    QToolBar *m_toolbar = nullptr;
    int m_defaultActionMode = 0;

    QAction *m_connectAction = nullptr;
    QAction *m_sftpAction = nullptr;
    QAction *m_editAction = nullptr;
    QAction *m_duplicateAction = nullptr;
    QAction *m_deleteAction = nullptr;
};
