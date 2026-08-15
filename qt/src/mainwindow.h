#pragma once

#include <QMainWindow>

class QAction;
class QLabel;
class QLineEdit;
class QListWidget;
class QModelIndex;
class QTableView;
class ProfileFilterModel;
class ProfileModel;
struct RemminaProfile;

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QString backend, QWidget *parent = nullptr);

private slots:
    void reloadProfiles();
    void connectSelected();
    void editSelected();
    void createProfile();
    void openProfileFolder();
    void showAbout();

private:
    void setupActions();
    void setupUi();
    void updateGroups();
    void updateStatus();
    const RemminaProfile *selectedProfile() const;
    void launchBackend(const QStringList &arguments) const;

    QString m_backend;
    ProfileModel *m_model = nullptr;
    ProfileFilterModel *m_proxy = nullptr;
    QTableView *m_table = nullptr;
    QListWidget *m_groups = nullptr;
    QLineEdit *m_search = nullptr;
    QLabel *m_menuStatus = nullptr;

    QAction *m_connectAction = nullptr;
    QAction *m_editAction = nullptr;
};
