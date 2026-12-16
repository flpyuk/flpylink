#pragma once

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QVector>

// One KIO listing, then stable in-memory pages. Never re-list a changing
// directory to resolve an offset. This is observation order, not a filesystem
// transaction. Keep a hard cap on both entries and serialized metadata.
class AgentFileListing {
public:
    static constexpr int MaxPage = 250;
    static constexpr int MaxRows = 8192;
    static constexpr int MaxBytes = 2 * 1024 * 1024;

    explicit AgentFileListing(int pageSize) : m_pageSize(pageSize) {}

    void append(const QJsonObject &entry)
    {
        ++m_seen;
        if (m_rows.size() >= MaxRows || m_bytes >= MaxBytes ||
            entry.value(QStringLiteral("name")).toString().size() > 400)
            return;
        const auto size = QJsonDocument(entry).toJson(QJsonDocument::Compact).size() + 1;
        if (m_bytes + size > MaxBytes) {
            m_bytes = MaxBytes;
            return;
        }
        m_bytes += size;
        m_rows.append(entry);
    }

    bool isContinuation(int offset) const
    {
        return offset > 0 && offset < m_rows.size() && offset % m_pageSize == 0;
    }

    QJsonObject page(QJsonObject metadata, int offset) const
    {
        const int end = qMin<int>(offset + m_pageSize, m_rows.size());
        QJsonArray rows;
        for (int i = offset; i < end; ++i) rows.append(m_rows.at(i));
        metadata.insert(QStringLiteral("entries"), rows);
        metadata.insert(QStringLiteral("offset"), offset);
        metadata.insert(QStringLiteral("page_size"), m_pageSize);
        metadata.insert(QStringLiteral("total_entries"), m_seen);
        metadata.insert(QStringLiteral("omitted_entries"), m_seen - m_rows.size());
        metadata.insert(QStringLiteral("has_more"), end < m_rows.size());
        metadata.insert(QStringLiteral("truncated"), end < m_seen);
        metadata.remove(QStringLiteral("next_offset"));
        if (end < m_rows.size()) metadata.insert(QStringLiteral("next_offset"), end);
        return metadata;
    }

private:
    QVector<QJsonObject> m_rows;
    int m_pageSize;
    qint64 m_seen = 0;
    qsizetype m_bytes = 0;
};
