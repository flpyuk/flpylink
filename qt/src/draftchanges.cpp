#include "draftchanges.h"

#include <QHash>
#include <QStringView>
#include <algorithm>
#include <optional>

namespace DraftChanges {
namespace {
using Lines = QList<int>;

void append(Report &report, const Change &next)
{
    if (!report.changes.isEmpty()) {
        auto &last = report.changes.last();
        if ((last.original.end() == next.original.start && last.draft.end() == next.draft.start)
            || report.changes.size() == MaxChanges) {
            last.original.count = next.original.end() - last.original.start;
            last.draft.count = next.draft.end() - last.draft.start;
            return;
        }
    }
    report.changes.append(next);
}

// Bounded Myers shortest edit script. Interned IDs make each comparison
// constant time, including on repeated long lines. Trace storage <= 520 KiB.
std::optional<Report> shortest(const Lines &a, const Lines &b, int start)
{
    const int n = int(a.size()), m = int(b.size());
    const int limit = qMin(MaxChanges, n + m);
    if (qAbs(n - m) > limit) return std::nullopt;
    const int offset = limit + 1;
    Lines front(2 * limit + 3);
    QList<Lines> trace;
    int budget = 1000000;
    const auto down = [offset](const Lines &row, int d, int k) {
        return k == -d || (k != d && row[offset + k - 1] < row[offset + k + 1]);
    };

    for (int d = 0; d <= limit; ++d) {
        for (int k = -d; k <= d; k += 2) {
            const int index = offset + k;
            int x = down(front, d, k) ? front.at(index + 1) : front.at(index - 1) + 1;
            int y = x - k;
            while (x < n && y < m && a.at(x) == b.at(y)) {
                if (--budget < 0) return std::nullopt;
                ++x;
                ++y;
            }
            front[index] = x;
            if (x != n || y != m) continue;
            QList<Change> edits;
            for (int step = d; step > 0; --step) {
                const auto &previous = trace.at(step - 1);
                const int diagonal = x - y;
                const bool insert = down(previous, step, diagonal);
                const int from = diagonal + (insert ? 1 : -1);
                x = previous.at(offset + from);
                y = x - from;
                edits.append(Change{{start + x, insert ? 0 : 1}, {start + y, insert ? 1 : 0}});
            }
            Report result;
            for (auto it = edits.crbegin(); it != edits.crend(); ++it) append(result, *it);
            return result;
        }
        trace.append(front);
    }
    return std::nullopt;
}

// On a rewrite, do not allocate a quadratic LCS table or thousands of Qt
// selections. Anchor on the longest ordered sequence of shared unique lines,
// then trim equal edges inside each gap. Never hide a changed row.
Report grouped(const Lines &a, const Lines &b, int start, int symbols)
{
    const auto positions = [symbols](const Lines &lines) {
        Lines where(symbols, -1);
        for (int i = 0; i < lines.size(); ++i) {
            int &position = where[lines.at(i)];
            position = (position == -1) ? i : -2;
        }
        return where;
    };
    const Lines left = positions(a), right = positions(b);
    Lines tails, parent(a.size(), -1);
    const auto mapped = [&](int i) { return right.at(a.at(i)); };
    for (int i = 0; i < a.size(); ++i) {
        if (left.at(a.at(i)) < 0 || mapped(i) < 0) continue;
        auto it = std::lower_bound(tails.begin(), tails.end(), mapped(i),
                                   [&](int index, int value) { return mapped(index) < value; });
        if (it != tails.begin()) parent[i] = *(it - 1);
        if (it == tails.end()) tails.append(i);
        else *it = i;
    }
    Lines anchors;
    for (int i = tails.isEmpty() ? -1 : tails.last(); i >= 0; i = parent.at(i))
        anchors.append(i);
    Report result;
    result.grouped = true;
    int x = 0, y = 0;
    const auto gap = [&](int toX, int toY) {
        while (x < toX && y < toY && a.at(x) == b.at(y)) { ++x; ++y; }
        while (x < toX && y < toY && a.at(toX - 1) == b.at(toY - 1)) { --toX; --toY; }
        if (x < toX || y < toY)
            append(result, {{start + x, toX - x}, {start + y, toY - y}});
    };
    for (auto it = anchors.crbegin(); it != anchors.crend(); ++it) {
        gap(*it, mapped(*it));
        x = *it + 1;
        y = mapped(*it) + 1;
    }
    gap(int(a.size()), int(b.size()));
    return result;
}
}

Report compare(const QString &original, const QString &draft)
{
    if (original == draft) return {};
    const auto before = QStringView(original).split(QLatin1Char('\n'));
    const auto after = QStringView(draft).split(QLatin1Char('\n'));
    int start = 0, n = int(before.size()), m = int(after.size());
    while (start < n && start < m && before.at(start) == after.at(start)) ++start;
    while (start < n && start < m && before.at(n - 1) == after.at(m - 1)) { --n; --m; }
    if (n == start || m == start)
        return Report{{Change{{start, n - start}, {start, m - start}}}, false};

    QHash<QStringView, int> symbols;
    const auto intern = [&](const QList<QStringView> &lines, int end) {
        Lines ids;
        ids.reserve(end - start);
        for (int i = start; i < end; ++i) {
            const auto line = lines.at(i);
            int id = symbols.value(line, -1);
            if (id < 0) {
                id = int(symbols.size());
                symbols.insert(line, id);
            }
            ids.append(id);
        }
        return ids;
    };
    const Lines a = intern(before, n);
    const Lines b = intern(after, m);
    if (auto result = shortest(a, b, start)) return std::move(*result);
    return grouped(a, b, start, int(symbols.size()));
}
}
