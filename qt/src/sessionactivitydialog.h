#pragma once

#include <QDialog>
#include <QList>

class QBoxLayout;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QTabBar;

// A view of the existing session registry, not a second source of grants.
// Keep only display metadata and stable IDs (never paths or terminal content).
class SessionActivityDialog final : public QDialog {
    Q_OBJECT
public:
    enum class Action { Open, Take, Share, Give, Revoke, Close };
    explicit SessionActivityDialog(QWidget *parent = nullptr);
    void updateSnapshot(const QStringList &tabs, const QStringList &tasks);
    void showNotice(const QString &message);

signals:
    void actionRequested(Action action, QString id);

protected:
    void resizeEvent(QResizeEvent *event) override;
    bool eventFilter(QObject *watched, QEvent *event) override;

private:
    struct Row {
        QString id, sessionId, title, detail, access, owner;
        bool active = false;
        bool background = false;
        bool granted = false;
        bool task = false;
        bool operator==(const Row &) const = default;
    };
    void filter();
    void updateControls();
    void dispatch(Action action);
    const Row *current() const;

    QList<Row> m_rows;
    QLineEdit *m_search;
    QTabBar *m_categories;
    QListWidget *m_list;
    QLabel *m_counts, *m_empty, *m_hint;
    QPushButton *m_open, *m_take, *m_share, *m_give, *m_revoke, *m_close;
    QBoxLayout *m_actions;
};
