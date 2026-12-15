#include "ReviewMapping.h"
#include "core/ImageNameOrder.h"
#include <QHash>
#include <QSet>
#include <algorithm>
#include <limits>
#include <numeric>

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

// Use only the final digit run of the filename stem, never a chapter directory or extension.
struct PageNumbers {
    QHash<int, int> index;
    int first{std::numeric_limits<int>::max()};
    bool ambiguous{};

    explicit PageNumbers(const QStringList& names)
    {
        for (int i = 0; i < names.size(); ++i) {
            auto stem = QStringView(names.at(i));
            stem = stem.mid(stem.lastIndexOf('/') + 1);
            if (const auto dot = stem.lastIndexOf('.'); dot > 0)
                stem = stem.left(dot);
            auto end = stem.size();
            while (end && !stem[end - 1].isDigit())
                --end;
            auto start = end;
            while (start && stem[start - 1].isDigit())
                --start;
            bool ok = false;
            const auto number = stem.mid(start, end - start).toInt(&ok);
            if (!ok)
                continue;
            first = std::min(first, number);
            const bool duplicate = index.contains(number);
            ambiguous |= duplicate;
            index.insert(number, duplicate ? -1 : i);
        }
    }

    // Infer a shift only if the entire series agrees, including internal gaps.
    int offsetTo(const PageNumbers& other) const
    {
        if (index.size() < 2 || index.size() != other.index.size() || ambiguous || other.ambiguous)
            return 0;
        const int offset = other.first - first;
        bool consecutive = false;
        for (auto it = index.cbegin(); it != index.cend(); ++it) {
            const auto target = qint64(it.key()) + offset;
            if (target > std::numeric_limits<int>::max() || !other.index.contains(static_cast<int>(target)))
                return 0;
            consecutive |= index.contains(it.key() - 1);
        }
        return consecutive ? offset : 0;
    }
};

QList<int> naturalOrder(const QStringList& names)
{
    QList<int> order(names.size());
    std::iota(order.begin(), order.end(), 0);
    std::ranges::sort(order, [&](int i, int j) { return imageNameLess(names.at(i), names.at(j)); });
    return order;
}

ReviewMapping match(const QStringList& original, const QStringList& result, bool infer)
{
    const auto a = keys(original), b = keys(result);
    ReviewMapping rows;
    for (int i = 0; i < a.size(); ++i)
        rows.append(ReviewRow{i});
    QSet<int> used;
    bool ambiguous = false;
    for (bool stem : {false, true}) {
        const auto left = unique(a, stem), right = unique(b, stem);
        ambiguous |= left.size() != a.size() || right.size() != b.size();
        for (auto it = left.cbegin(); it != left.cend(); ++it) {
            const int i = it.value(), j = right.value(it.key(), -1);
            if (i < 0 || j < 0 || rows.at(i).b >= 0 || used.contains(j))
                continue;
            rows[i] = {i, j, stem ? MatchBasis::Stem : MatchBasis::Path};
            used.insert(j);
        }
    }
    if (infer && !ambiguous && used.size() < std::min(a.size(), b.size())) {
        const PageNumbers left(a), right(b);
        // A numbered filename anchor proves the numbering agrees. Ignore unnumbered covers.
        const bool anchored = std::ranges::any_of(left.index, [&](int i) { return i >= 0 && rows.at(i).b >= 0; });
        const auto offset = anchored ? 0 : left.offsetTo(right);
        for (auto it = left.index.cbegin(); it != left.index.cend(); ++it) {
            const int i = it.value(), j = right.index.value(it.key() + offset, -1);
            if (i >= 0 && j >= 0 && rows.at(i).b < 0 && !used.contains(j)) {
                rows[i] = {i, j, MatchBasis::Number};
                used.insert(j);
            }
        }
        if (used.isEmpty() && a.size() == b.size() && !left.ambiguous && !right.ambiguous) {
            const auto orderA = naturalOrder(a), orderB = naturalOrder(b);
            for (int i = 0; i < orderA.size(); ++i)
                rows[orderA[i]] = {orderA[i], orderB[i], MatchBasis::Order};
        }
    }
    return complete(std::move(rows), static_cast<int>(b.size()));
}
} // namespace

ReviewMapping matchReviewPages(const QStringList& original, const QStringList& result)
{
    return match(original, result, false);
}

ReviewMapping initialReviewMapping(const QStringList& original, const QStringList& result)
{
    return match(original, result, true);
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
        if (row.basis < MatchBasis::Path || row.basis > MatchBasis::Order || row.a != (i < originals ? i : -1) ||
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

namespace {
struct Inventory {
    int originals{};
    QVector<int> owner;
    explicit Inventory(const ReviewMapping& rows)
    {
        for (const auto& r : rows) {
            originals += r.a >= 0;
            if (r.b >= 0)
                owner.append(-1);
        }
        for (const auto& r : rows)
            if (r.b >= 0 && r.b < owner.size())
                owner[r.b] = r.a;
    }
    PairRange range(const ReviewMapping& rows, int a, int b) const
    {
        if (a < 0 || b < 0 || !validReviewMapping(rows, originals, static_cast<int>(owner.size())))
            return {};
        int count = 0;
        while (a < originals && b < owner.size()) {
            for (int i : {a, owner.at(b)})
                if (i >= 0 && rows.at(i).basis == MatchBasis::Manual)
                    return {count, i};
            ++count;
            ++a;
            ++b;
        }
        return {count};
    }
};
} // namespace

PairRange reviewPairRange(const ReviewMapping& rows, int a, int b)
{
    return Inventory(rows).range(rows, a, b);
}

ReviewMapping pairReviewPages(const ReviewMapping& rows, int a, int b, int count, bool exchange)
{
    const Inventory inventory(rows);
    count = std::min(count, inventory.range(rows, a, b).count);
    if (count < 1 || (exchange && count != 1))
        return rows;
    auto next = rows.mid(0, inventory.originals);
    for (int i = a, j = b; i - a < count; ++i, ++j) {
        const int old = inventory.owner.at(j);
        if (old == i)
            continue;
        if (old >= 0 && next.at(old).b == j)
            next[old] =
                exchange && rows.at(i).b >= 0 ? ReviewRow{old, rows.at(i).b, MatchBasis::Adjusted} : ReviewRow{old};
        next[i] = {i, j, MatchBasis::Adjusted};
    }
    return complete(std::move(next), static_cast<int>(inventory.owner.size()));
}

ReviewMapping unpairReviewPages(const ReviewMapping& rows, const QList<int>& originals)
{
    const Inventory inventory(rows);
    auto next = rows.mid(0, inventory.originals);
    for (int a : originals)
        if (a >= 0 && a < next.size() && next.at(a).basis != MatchBasis::Manual)
            next[a] = {a};
    return complete(std::move(next), static_cast<int>(inventory.owner.size()));
}

ReviewMapping fillReviewGaps(const ReviewMapping& rows, const ReviewMapping& matches)
{
    const Inventory inventory(rows);
    auto next = rows.mid(0, inventory.originals);
    for (const auto& match : matches)
        if (match.a >= 0 && match.a < next.size() && next.at(match.a).b < 0 && match.b >= 0 &&
            inventory.owner.value(match.b, -2) == -1)
            next[match.a] = match;
    return complete(std::move(next), static_cast<int>(inventory.owner.size()));
}
} // namespace labelqt::core
