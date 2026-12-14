#include "ReviewMapping.h"
#include <QHash>
#include <QSet>
#include <algorithm>

namespace labelqt::core {
namespace {
// Strip one common wrapper only. Do not equate Chapter1/01 and Chapter2/01 within a source.
QStringList keys(const QStringList& names)
{
    if (names.isEmpty())
        return {};
    const auto prefix = names.first().left(names.first().indexOf('/') + 1);
    const bool wrapped =
        !prefix.isEmpty() && std::ranges::all_of(names, [&](const auto& n) { return n.startsWith(prefix); });
    QStringList result;
    for (const auto& name : names)
        result.append(name.mid(wrapped ? prefix.size() : 0).normalized(QString::NormalizationForm_C).toCaseFolded());
    return result;
}

QHash<QString, int> unique(const QStringList& names, bool stem)
{
    QHash<QString, int> index;
    for (int i = 0; i < names.size(); ++i) {
        auto key = names.at(i);
        const auto dot = key.lastIndexOf('.');
        if (stem && dot > key.lastIndexOf('/') + 1)
            key.truncate(dot);
        index.insert(key, index.contains(key) ? -1 : i);
    }
    return index;
}

ReviewMapping complete(ReviewMapping rows, int count)
{
    QSet<int> used;
    for (const auto& row : rows)
        if (row.b >= 0)
            used.insert(row.b);
    for (int i = 0; i < count; ++i)
        if (!used.contains(i))
            rows.append({-1, i});
    return rows;
}
} // namespace

ReviewMapping matchReviewPages(const QStringList& original, const QStringList& result)
{
    const auto a = keys(original), b = keys(result);
    ReviewMapping rows;
    for (int i = 0; i < a.size(); ++i)
        rows.append(ReviewRow{i});
    QSet<int> used;
    for (bool stem : {false, true}) {
        const auto left = unique(a, stem), right = unique(b, stem);
        for (auto it = left.cbegin(); it != left.cend(); ++it) {
            const int i = it.value(), j = right.value(it.key(), -1);
            if (i < 0 || j < 0 || rows.at(i).b >= 0 || used.contains(j))
                continue;
            rows[i] = {i, j, stem ? MatchBasis::Stem : MatchBasis::Path};
            used.insert(j);
        }
    }
    return complete(std::move(rows), static_cast<int>(b.size()));
}

QList<int> bindReviewImages(const QStringList& oldNames, const QList<QByteArray>& oldDigests, const QStringList& names,
                            const QList<QByteArray>& digests)
{
    const auto paths = matchReviewPages(oldNames, names);
    QList<int> matches(oldNames.size(), -1);
    QSet<int> used;
    QHash<QByteArray, int> before, after;
    const auto add = [](auto& index, const QByteArray& digest, int i) {
        if (!digest.isEmpty())
            index.insert(digest, index.contains(digest) ? -1 : i);
    };
    for (int i = 0; i < oldNames.size(); ++i) {
        const auto j = paths.at(i).b;
        if (j >= 0 && !oldDigests.value(i).isEmpty() && oldDigests.value(i) == digests.value(j)) {
            matches[i] = j;
            used.insert(j);
        }
        else
            add(before, oldDigests.value(i), i);
    }
    for (int j = 0; j < names.size(); ++j)
        if (!used.contains(j))
            add(after, digests.value(j), j);
    for (auto it = before.cbegin(); it != before.cend(); ++it) {
        const int j = after.value(it.key(), -1);
        if (it.value() >= 0 && j >= 0) {
            matches[it.value()] = j;
            used.insert(j);
        }
    }
    for (int i = 0; i < oldNames.size(); ++i)
        if (matches.at(i) < 0 && !used.contains(paths.at(i).b))
            matches[i] = paths.at(i).b;
    return matches;
}

bool validReviewMapping(const ReviewMapping& rows, int originals, int results)
{
    if (originals < 0 || results < 0 || rows.size() < originals || rows.size() > qint64(originals) + results)
        return false;
    QSet<int> seen;
    int extra = -1;
    for (int i = 0; i < rows.size(); ++i) {
        const auto& row = rows.at(i);
        if (row.basis < MatchBasis::Path || row.basis > MatchBasis::Unmatched || row.a != (i < originals ? i : -1) ||
            row.b < -1 || row.b >= results || (row.b >= 0 && seen.contains(row.b)) || (row.a < 0 && row.b <= extra) ||
            ((row.a < 0 || row.b < 0) != (row.basis == MatchBasis::Unmatched)))
            return false;
        if (row.a < 0)
            extra = row.b;
        if (row.b >= 0)
            seen.insert(row.b);
    }
    return seen.size() == results;
}

ReviewMapping pairReviewPages(const ReviewMapping& rows, int row, int candidate, int count)
{
    if (row < 0 || row >= rows.size() || candidate < -1 || count < 1)
        return rows;
    const int n = static_cast<int>(std::ranges::count_if(rows, [](const auto& r) { return r.a >= 0; }));
    const int m = static_cast<int>(std::ranges::count_if(rows, [](const auto& r) { return r.b >= 0; }));
    const auto& current = rows.at(row);
    int a = current.a < 0 ? candidate : current.a;
    int b = current.a < 0 ? current.b : candidate;
    if (a < 0 || a >= n || b >= m)
        return rows;
    if (!validReviewMapping(rows, n, m))
        return rows;
    auto next = rows.mid(0, n);
    if (b < 0) {
        next[a] = {a};
    }
    else {
        QVector<int> owner(m, -1);
        for (const auto& r : next)
            if (r.b >= 0)
                owner[r.b] = r.a;
        for (int i = a, j = b; i < n && j < m && i - a < count; ++i, ++j) {
            const int old = owner.at(j);
            if (i != a &&
                (rows.at(i).basis == MatchBasis::Manual || (old >= 0 && rows.at(old).basis == MatchBasis::Manual)))
                break;
            if (old >= 0 && next.at(old).b == j)
                next[old] = {old};
            next[i] = {i, j, MatchBasis::Manual};
        }
    }
    return complete(std::move(next), m);
}
} // namespace labelqt::core
