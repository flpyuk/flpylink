#pragma once

#include <QMainWindow>
#include <QUrl>
#include <QVector>

#include "profilemodel.h"

class QAction;
class QLabel;
class QLineEdit;
class QStandardItemModel;
class QTableView;

class SftpWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit SftpWindow(const RemminaProfile &profile, QWidget *parent = nullptr);

private:
    void setupUi();
    void loadUrl(const QUrl &url, bool addHistory = true);
    void refresh();
    void goBack();
    void goUp();
    void openSelected(const QModelIndex &index);
    void uploadUrls(const QList<QUrl> &urls, const QUrl &destination = {});
    void updateActions();
    static QUrl profileUrl(const RemminaProfile &profile);

    RemminaProfile m_profile;
    QUrl m_currentUrl;
    QVector<QUrl> m_history;    QLineEdit *m_address = nullptr;
    QTableView *m_view = nullptr;
    QStandardItemModel *m_model = nullptr;
    QLabel *m_status = nullptr;
    QAction *m_backAction = nullptr;
    QAction *m_upAction = nullptr;
    QAction *m_refreshAction = nullptr;
};