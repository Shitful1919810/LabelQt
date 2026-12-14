#include "ReviewState.h"
#include <QSet>
#include <algorithm>

namespace labelqt::core {
bool ReviewIssue::valid() const
{
    if (number < 1 || id.isNull() || image < -1 || (detached() && (!previous || missing())) || category < Omission ||
        category > Missing || note.size() > 240 || !note.isValidUtf16() || note.contains(QChar::Null))
        return false;
    if (previous) {
        auto original = *this;
        original.previous.reset();
        original.image = 0;
        original.region = previous->region;
        if (previous->name.isEmpty() || previous->digest.size() != 32 || !original.valid())
            return false;
    }
    if (missing())
        return region == QRectF(0, 0, 1, 1);
    return region.left() >= 0 && region.top() >= 0 && region.right() <= 1 && region.bottom() <= 1 &&
           ((region.width() == 0 && region.height() == 0) || region.isValid());
}

bool ReviewState::valid(int originals, int results) const
{
    if (!validReviewMapping(rows, originals, results) || nextNumber < 1 || nextNumber > 1000000000 ||
        issues.size() > 10000)
        return false;
    QSet<int> keys;
    for (const auto& row : rows)
        keys.insert(key(row));
    if (!keys.contains(recheck))
        return false;
    QSet<int> approvedResults;
    for (auto it = passed.cbegin(); it != passed.cend(); ++it) {
        if (it.key() < 0 || it.key() >= originals || it.value() < 0 || recheck.contains(it.key()) ||
            rows.at(it.key()).b != it.value())
            return false;
        approvedResults.insert(it.value());
    }
    QSet<QUuid> seen;
    int previous = 0;
    for (const auto& issue : issues) {
        if (!issue.valid() || issue.number <= previous || issue.number >= nextNumber || seen.contains(issue.id) ||
            issue.image >= (issue.missing() ? originals : results) ||
            (!issue.resolved &&
             (issue.missing() ? passed.contains(issue.image) : approvedResults.contains(issue.image))))
            return false;
        previous = issue.number;
        seen.insert(issue.id);
    }
    return true;
}

QVector<int> ReviewState::issueRows() const
{
    QHash<int, int> results;
    for (int i = 0; i < rows.size(); ++i)
        if (rows.at(i).b >= 0)
            results.insert(rows.at(i).b, i);
    QVector<int> indexes;
    indexes.reserve(issues.size());
    for (const auto& issue : issues)
        indexes.append(issue.missing() ? issue.image : results.value(issue.image, -1));
    return indexes;
}

bool ReviewState::blocked(const ReviewRow& row) const
{
    return row.a < 0 || row.b < 0 ||
           std::ranges::any_of(issues, [&](const auto& issue) { return !issue.resolved && issue.belongs(row); });
}

void ReviewState::remap(ReviewMapping mapping)
{
    QSet<int> pendingResults;
    for (const auto& row : std::as_const(rows))
        if (recheck.contains(key(row)) && row.b >= 0)
            pendingResults.insert(row.b);
    recheck.removeIf([](int k) { return k < 0; });
    for (const auto& row : mapping)
        if (pendingResults.contains(row.b))
            recheck.insert(key(row));
    rows = std::move(mapping);
    passed.removeIf([this](auto it) { return recheck.contains(it.key()) || rows.value(it.key()).b != it.value(); });
}

bool ReviewState::put(ReviewIssue issue, const ReviewRow& row)
{
    if (!issue.valid() || !issue.belongs(row))
        return false;
    if (issue.number == nextNumber) {
        if (issue.missing() && row.b >= 0)
            return false;
        issues.append(issue);
        ++nextNumber;
    }
    else {
        auto it = std::ranges::find(issues, issue.id, &ReviewIssue::id);
        if (it == issues.end() || it->number != issue.number || (!it->detached() && it->image != issue.image) ||
            it->missing() != issue.missing())
            return false;
        *it = issue;
    }
    if (!issue.resolved)
        passed.remove(row.a);
    return true;
}
} // namespace labelqt::core
