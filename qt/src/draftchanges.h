#pragma once

#include <QList>
#include <QString>

// Read-only line ranges, never a patch format. Coordinates are zero-based;
// zero length is an insertion point (including one past the final line).
namespace DraftChanges {
struct Span {
    int start;
    int count;
    int end() const { return start + count; }
};

struct Change {
    Span original;
    Span draft;
};

struct Report {
    QList<Change> changes;
    bool grouped = false;  // A range may also include unchanged lines.
};

inline constexpr int MaxChanges = 256;

// Inputs are already limited to 1 MiB and 50,000 lines by RemoteTextEditor.
// This does not read files, use an external diff tool or normalize Unicode.
Report compare(const QString &original, const QString &draft);
}
