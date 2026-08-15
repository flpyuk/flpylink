#pragma once

#include <QUrl>
#include <QVector>
#include <QWidget>

#include "profilemodel.h"

class QAction;
class QLabel;
class QLineEdit;
class QStandardItemModel;
class QTableView;

class SftpSessionPage final : public QWidget {
    Q_OBJECT

public:
    explicit SftpSessionPage(const RemminaProfile &profile, QWidget *parent = nullptr);
    QString displayName() const;
    const RemminaProfile &profile() const { return m_profile; }
    void refresh();

signals:
    void statusChanged(const QString &status);
private:
    void setupUi();
    void loadUrl(const QUrl &url, bool addHistory = true);
    void goBack();
    void goUp();
    void openSelected(const QModelIndex &index);
    void uploadUrls(const QList<QUrl> &urls, const QUrl &destination = {});
    void updateActions();
    QUrl authenticatedUrl(const QUrl &url) const;
    QByteArray savedPassword() const;
    static QUrl profileUrl(const RemminaProfile &profile);

    RemminaProfile m_profile;
    QUrl m_currentUrl;
    QVector<QUrl> m_history;
    QLineEdit *m_address = nullptr;
    QTableView *m_view = nullptr;
    QStandardItemModel *m_model = nullptr;
    QLabel *m_status = nullptr;
    QAction *m_backAction = nullptr;
    QAction *m_upAction = nullptr;
    QAction *m_refreshAction = nullptr;
    mutable QByteArray m_cachedPassword;
    mutable bool m_passwordLoaded = false;
};
