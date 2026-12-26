#pragma once

#include <QWidget>

class QLabel;
class QTableWidget;
class QToolButton;
struct RemminaProfile;

class SshForwardPanel final : public QWidget {
    Q_OBJECT

public:
    explicit SshForwardPanel(const RemminaProfile &profile, QWidget *parent = nullptr);
    ~SshForwardPanel() override;
    void setControlPath(const QString &path);
    void setConnected(bool connected, bool allowAutoStart);
    // Called when the owning SSH connection shuts down. Its OpenSSH master
    // owns the listeners, so no additional connection is needed to reap them.
    void stopAll();

signals:
    void collapseRequested();
    void runningCountChanged(int count);

private:
    struct Rule;
    void loadRules();
    bool saveRules();
    void editRule(int row);
    void removeSelected();
    void request(int row);
    void refresh();
    QString m_settingsKey;
    QString m_controlPath;
    QByteArray m_saved;
    QList<Rule> m_rules;
    QTableWidget *m_table;
    QLabel *m_hint;
    QLabel *m_empty;
    QToolButton *m_toggle;
    QToolButton *m_edit;
    QToolButton *m_delete;
    bool m_connected = false;
    int m_count = 0;
};
