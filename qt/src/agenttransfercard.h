#pragma once

#include <functional>
#include <utility>
#include <QBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QLocale>
#include <QProgressBar>
#include <QPushButton>
#include <QTimer>
#include "dialogchrome.h"

// The directory planner owns one bounded batch per file tab. Observe that
// same job; do not make a second listing or send polling requests over MCP.
class AgentTransferCard final : public QWidget {
public:
    explicit AgentTransferCard(QWidget *parent) : QWidget(parent)
    {
        setObjectName(QStringLiteral("agentTreeTransfer"));
        setBackgroundRole(QPalette::AlternateBase);
        setAutoFillBackground(true);
        auto *root = new QVBoxLayout(this);
        root->setContentsMargins(12, 6, 12, 6);
        root->setSpacing(4);
        auto *line = new QHBoxLayout;
        auto *text = new QVBoxLayout;
        text->setSpacing(2);
        m_title = new QLabel(this);
        m_title->setObjectName(QStringLiteral("agentTreeTitle"));
        auto font = m_title->font();
        font.setBold(true);
        m_title->setFont(font);
        m_summary = new QLabel(this);
        m_summary->setObjectName(QStringLiteral("agentTreeSummary"));
        for (auto *label : {m_title, m_summary}) {
            label->setWordWrap(true);
            label->setTextFormat(Qt::PlainText);
            text->addWidget(label);
        }
        line->addLayout(text, 1);
        m_button = new QPushButton(this);
        m_button->setObjectName(QStringLiteral("agentTreeStop"));
        m_button->setAutoDefault(false);
        DialogChrome::button(m_button);
        line->addWidget(m_button);
        root->addLayout(line);
        m_progress = new QProgressBar(this);
        m_progress->setObjectName(QStringLiteral("agentTreeProgress"));
        m_progress->setAccessibleName(tr("本批次已写入的文件"));
        m_progress->setTextVisible(false);
        m_progress->setFixedHeight(5);
        m_progress->setStyleSheet(QStringLiteral(
            "QProgressBar { border: 0px; background: palette(base); border-radius: 2px; }"
            "QProgressBar::chunk { background: palette(highlight); border-radius: 2px; }"));
        root->addWidget(m_progress);

        connect(m_button, &QPushButton::pressed, this, [this] { m_pressed = m_id; });
        connect(m_button, &QPushButton::clicked, this, [this] {
            // A completed batch can be replaced while the button is down.
            if (m_id.isEmpty() || m_pressed != m_id) return;
            if (const auto cancel = m_cancel) cancel();
            else clear();
        });
        m_poll.setInterval(300);
        connect(&m_poll, &QTimer::timeout, this, [this] {
            if (isVisible() && m_snapshot) present(m_snapshot(), QStringLiteral("running"));
        });
        hide();
    }

    void begin(const QString &id, bool download, bool preview, bool overwrite,
               std::function<QJsonObject()> snapshot, std::function<void()> cancel)
    {
        m_id = id;
        m_download = download;
        m_preview = preview;
        m_overwrite = overwrite;
        m_snapshot = std::move(snapshot);
        m_cancel = std::move(cancel);
        m_button->setText(tr("停止"));
        m_button->setToolTip(tr("仅停止这一批任务。已经写入的文件不会回滚，也不会撤销标签授权。"));
        present(m_snapshot(), QStringLiteral("running"));
        m_poll.start();
        show();
    }

    void finish(const QString &id, const QJsonObject &snapshot)
    {
        if (m_id != id) return;
        stopWatching();
        m_button->setText(tr("收起"));
        m_button->setToolTip(tr("收起本次结果"));
        present(snapshot, snapshot.value(QStringLiteral("state")).toString());
    }

    void clear()
    {
        stopWatching();
        m_id.clear();
        m_pressed.clear();
        m_title->clear();
        m_summary->clear();
        m_progress->reset();
        hide();
    }

private:
    void stopWatching()
    {
        m_poll.stop();
        m_snapshot = {};
        m_cancel = {};
    }

    void present(const QJsonObject &snapshot, const QString &state)
    {
        const auto phase = snapshot.value(QStringLiteral("phase")).toString();
        const bool running = state == QStringLiteral("running");
        const auto total = snapshot.value(QStringLiteral("files_total")).toInt();
        const auto done = snapshot.value(m_download ? QStringLiteral("files_downloaded")
                                                   : QStringLiteral("files_uploaded")).toInt();
        const auto bytes = snapshot.value(m_download ? QStringLiteral("bytes_downloaded")
                                                    : QStringLiteral("bytes_uploaded")).toInteger();
        const auto skipped = snapshot.value(QStringLiteral("files_skipped_existing")).toInt();
        const auto errors = snapshot.value(QStringLiteral("errors_total")).toInt();
        const auto active = snapshot.value(QStringLiteral("files_in_flight")).toInt();
        const auto created = snapshot.value(QStringLiteral("folders_created")).toInt();
        const bool scanning = phase == QStringLiteral("scanning");
        QString stage;
        if (running) {
            if (scanning) stage = tr("扫描目录");
            else if (m_preview || phase == QStringLiteral("preflighting")) stage = tr("核对目标");
            else if (phase == QStringLiteral("creating_folders")) stage = tr("创建目录");
            else stage = tr("传输中");
        } else if (state == QStringLiteral("completed")) stage = tr("已完成");
        else if (state == QStringLiteral("partial")) stage = errors ? tr("部分失败") : tr("已跳过同名文件");
        else if (state == QStringLiteral("timed_out")) stage = tr("已超时");
        else if (state == QStringLiteral("cancelled")) stage = tr("已停止");
        else stage = tr("失败");
        auto title = m_download ? tr("AI 批量下载") : tr("AI 批量上传");
        if (m_preview) title += tr("预览 · 不写入");
        else if (m_overwrite) title += tr(" · 允许覆盖");
        m_title->setText(title + QStringLiteral(" · ") + stage);
        QStringList detail;
        if (m_preview || (running && scanning)) detail << tr("发现 %1 个文件").arg(total);
        else detail << tr("已写入 %1 / %2").arg(done).arg(total) << QLocale().formattedDataSize(bytes);
        if (running && active > 0) detail << tr("传输中 %1").arg(active);
        if (!m_preview && created) detail << tr("新建目录 %1").arg(created);
        if (skipped) detail << tr("跳过 %1").arg(skipped);
        if (errors) detail << tr("错误 %1").arg(errors);
        m_summary->setText(detail.join(QStringLiteral("  ·  ")));
        // Count only completed writes. In-flight bytes and skipped files do
        // not become successes, and previews never show a completed bar.
        const bool showProgress = !m_preview && total > 0 && !scanning;
        m_progress->setVisible(showProgress);
        if (showProgress) {
            m_progress->setRange(0, total);
            m_progress->setValue(done);
        }
    }

    QString m_id, m_pressed;
    bool m_download = false, m_preview = false, m_overwrite = false;
    QLabel *m_title, *m_summary;
    QProgressBar *m_progress;
    QPushButton *m_button;
    QTimer m_poll;
    std::function<QJsonObject()> m_snapshot;
    std::function<void()> m_cancel;
};
