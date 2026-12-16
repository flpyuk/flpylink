#include "draftchanges.h"

#include <QElapsedTimer>
#include <QRandomGenerator>
#include <QStringList>
#include <algorithm>

using namespace DraftChanges;

namespace {
void require(bool ok, const char *why)
{
    if (!ok) qFatal("Draft comparison: %s", why);
}

// Independent, tiny dynamic-programming oracle used only for the small cases.
int minimumEdits(const QStringList &a, const QStringList &b)
{
    QList<int> row(b.size() + 1);
    for (int j = 0; j <= b.size(); ++j) row[j] = j;
    for (int i = 0; i < a.size(); ++i) {
        int prior = row.at(0);
        row[0] = i + 1;
        for (int j = 0; j < b.size(); ++j) {
            const int next = row.at(j + 1);
            row[j + 1] = a.at(i) == b.at(j) ? prior : 1 + qMin(row.at(j), next);
            prior = next;
        }
    }
    return row.last();
}

Report check(const QStringList &a, const QStringList &b, bool exact)
{
    const auto report = compare(a.join('\n'), b.join('\n'));
    require(report.changes.size() <= MaxChanges, "too many ranges");
    require(report.changes.isEmpty() == (a == b), "empty result mismatch");
    int left = 0, right = 0, cost = 0;
    const auto unchanged = [&](int x, int y) {
        require(left <= x && right <= y && x <= a.size() && y <= b.size(), "range out of bounds");
        require(x - left == y - right, "missing edits");
        while (left < x) {
            require(a.at(left) == b.at(right), "a changed line is unmarked");
            ++left;
            ++right;
        }
    };
    for (const auto &part : report.changes) {
        require(part.draft.count >= 0 && part.original.count >= 0 &&
                part.draft.count + part.original.count > 0, "empty or negative span");
        require(!cost || left != part.original.start || right != part.draft.start, "unmerged adjacent ranges");
        unchanged(part.original.start, part.draft.start);
        cost += part.draft.count + part.original.count;
        left = part.original.end();
        right = part.draft.end();
    }
    unchanged(int(a.size()), int(b.size()));
    if (exact) require(!report.grouped && cost == minimumEdits(a, b), "not a shortest edit script");
    return report;
}
}

int main()
{
    const auto cases = check({"header", "old", "context", "remove", "body", "end"},
                             {"header", "new", "context", "body", "insert", "end"}, true);
    require(cases.changes.size() == 3 && cases.changes[1].draft.count == 0 &&
            cases.changes[2].original.count == 0, "expected separate replace, delete and insert");
    check({""}, {""}, true);
    check({"a"}, {"", "a", ""}, true);
    check({"a", ""}, {"a"}, true);
    check({"a", "b", "c"}, {"a", "b", "c", "d"}, true);
    check({"x\u00a0y", "é"}, {"x y", "e\u0301"}, true);
    QRandomGenerator random(0x5da2b213);
    const QStringList values{"", " ", "重复", "🍁", "header", "{", "}", "body", "\t", "\u00a0"};
    auto document = [&] {
        QStringList lines;
        for (int i = 0, n = random.bounded(1, 26); i < n; ++i)
            lines.append(values.at(random.bounded(int(values.size()))));
        return lines;
    };
    for (int i = 0; i < 5000; ++i) {
        const auto a = document();
        const auto b = document();
        check(a, b, true);
    }

    QElapsedTimer timer;
    timer.start();
    QStringList large, sparse, rewrite;
    for (int i = 0; i < 50000; ++i) {
        large.append(QString::number(i));
        sparse.append(i == 1 || i == 49998 ? QStringLiteral("changed") : large.last());
        rewrite.append(i % 2 ? QStringLiteral("replacement") : large.last());
    }
    const auto separated = check(large, sparse, false);
    require(!separated.grouped && separated.changes.size() == 2, "distant changes joined");
    const auto bounded = check(large, rewrite, false);
    require(bounded.grouped && bounded.changes.size() == MaxChanges, "large rewrite is unbounded");
    const auto repeated = check(QStringList(50000, "same"), QStringList(50000, "other"), false);
    require(repeated.grouped && repeated.changes.size() == 1, "duplicate-only rewrite");
    QStringList first(500, "old"), second(500, "new");
    first[250] = second[300] = "shared anchor";
    const auto anchored = check(first, second, false);
    require(anchored.grouped && anchored.changes.size() == 2, "shared anchor lost");
    check(QStringList(62, QString(16384, 'X')), QStringList(62, QString(16384, 'Y')), true);
    qInfo("5000 shortest-path oracle checks; bounded large-document cases in %lld ms",
          static_cast<long long>(timer.elapsed()));
    return 0;
}
