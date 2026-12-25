#pragma once

#include <QPointer>
#include <QWidget>

#include "profilemodel.h"

class VncDisplayWidget;
class VncWorker;
class QThread;

class VncSessionPage final : public QWidget {
    Q_OBJECT

public:
    explicit VncSessionPage(const RemminaProfile &profile, QWidget *parent = nullptr,
                            bool agentOrigin = false);
    ~VncSessionPage() override;

    QString displayName() const;
    const RemminaProfile &profile() const { return m_profile; }
    bool agentOrigin() const { return m_agentOrigin; }
    void reconnect();

signals:
    void statusChanged(const QString &status);
    void frameReceived(const QSize &size);

private:
    void startConnection();
    void stopConnection();

    RemminaProfile m_profile;
    const bool m_agentOrigin;
    VncDisplayWidget *m_display = nullptr;
    QThread *m_thread = nullptr;
    QPointer<VncWorker> m_worker;
};
