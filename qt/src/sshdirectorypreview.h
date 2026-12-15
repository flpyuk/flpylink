#pragma once

#include "sshsessionpage.h"
#include "sftpsessionpage.h"

#include <QAction>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QTimer>
#include <QVBoxLayout>

// A separate strip on the terminal, deliberately not the SFTP model, address
// bar or selection. The strip has no actions that can open, upload or navigate.
class SshDirectoryPreview final : public QFrame {
public:
    SshDirectoryPreview(SshSessionPage *terminal, SftpSessionPage *files, QAction *toggle)
        : QFrame(terminal), m_root(files->directoryPreviewRoot())
    {
        setObjectName(QStringLiteral("sshDirectoryPreview"));
        setBackgroundRole(QPalette::AlternateBase);
        setAutoFillBackground(true);
        setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        auto *row = new QHBoxLayout(this);
        row->setContentsMargins(10, 4, 10, 4);
        row->setSpacing(12);
        auto *badge = new QLabel(tr("只读预览"), this);
        auto font = badge->font();
        font.setWeight(QFont::DemiBold);
        badge->setFont(font);
        row->addWidget(badge);
        auto *lines = new QVBoxLayout;
        lines->setSpacing(1);
        auto *path = new QLabel(this);
        auto *summary = new QLabel(this);
        path->setObjectName(QStringLiteral("sshPreviewPath"));
        summary->setObjectName(QStringLiteral("sshPreviewSummary"));
        for (auto *label : {path, summary}) {
            label->setTextFormat(Qt::PlainText);
            label->setTextInteractionFlags(Qt::TextSelectableByMouse);
            label->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
            lines->addWidget(label);
        }
        row->addLayout(lines, 1);
        path->setText(tr("等待终端报告目录（OSC 7）"));
        summary->setText(tr("仅限近期快照，文件页位置不变"));
        terminal->layout()->addWidget(this);
        show();

        // Only while explicitly enabled, expire stale previews even if the
        // remote shell exits silently (QTermWidget auto-close is disabled).
        auto *expiry = new QTimer(this);
        expiry->setInterval(300);
        connect(terminal, &SshSessionPage::directoryReported, this, [this](const QString &next) {
            m_pending = next;
            m_received = true;
        });
        connect(files, &SftpSessionPage::statusChanged, this, [this, files, toggle] {
            if (files->directoryPreviewRoot() != m_root) toggle->setChecked(false);
        });
        connect(files, &QObject::destroyed, this, [toggle] { toggle->setChecked(false); });
        const auto grant = files->agentFileScope();
        connect(expiry, &QTimer::timeout, this, [this, terminal, files, toggle, path, summary, grant] {
            if (!terminal->agentSessionRunning()) {
                toggle->setChecked(false);
                toggle->setVisible(false);
                return;
            }
            if (!files->isVisible() || !terminal->isVisible() || window()->isMinimized() ||
                files->directoryPreviewRoot() != m_root || files->agentFileScope() != grant) {
                toggle->setChecked(false);
                return;
            }
            if (!m_received) return;
            const auto view = files->directoryPreviewSummary(m_pending);
            if (view.isEmpty()) {
                path->setText(tr("没有可核验的目录快照"));
                summary->setAccessibleDescription({});
                summary->setText(tr("仅限 15 秒内快照，请手动浏览"));
                m_received = false;
                m_pending.clear();
                return;
            }
            path->setText(m_pending);
            const auto description = tr("文件页不变  ·  ") + view;
            summary->setAccessibleDescription(description);
            summary->setText(summary->fontMetrics().elidedText(
                description, Qt::ElideRight, summary->contentsRect().width()));
        });
        connect(terminal, &SshSessionPage::directoryReportsStopped, this, [toggle] {
            toggle->setChecked(false);
        });
        connect(toggle, &QAction::toggled, this, [this, terminal, files, toggle, expiry](bool on) {
            if (on) return;
            expiry->stop();
            disconnect(terminal, nullptr, this, nullptr);
            disconnect(files, nullptr, this, nullptr);
            disconnect(toggle, nullptr, this, nullptr);
            terminal->watchDirectoryReports(false);
            hide();
            deleteLater();
        });
        expiry->start();
        terminal->watchDirectoryReports(true);
    }

private:
    const QUrl m_root;
    QString m_pending;
    bool m_received = false;
};
