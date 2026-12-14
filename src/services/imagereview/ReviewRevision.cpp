#include "ReviewRevision.h"
#include <algorithm>
namespace labelqt::services {
namespace {
using core::ReviewRow;
using core::ReviewState;
QList<QByteArray> digests(const ReviewSource& source)
{
    QList<QByteArray> result;
    for (const auto& p : source.pages)
        result.append(p.digest);
    return result;
}
QList<int> bindPages(const ReviewSource& from, const ReviewSource& to)
{
    return core::bindReviewImages(from.names(), digests(from), to.names(), digests(to));
}
bool same(const ReviewPage& a, const ReviewPage& b)
{
    return !a.digest.isEmpty() && a.digest == b.digest && a.size == b.size;
}
QString mismatch()
{
    return ReviewRevision::tr("The images cannot be matched safely. Check the original and result sources.");
}
} // namespace

ReviewSource::Result ReviewRevision::overlay(const ReviewSource& base, const ReviewSource& patch)
{
    // A patch replaces selected slots, never removes unmentioned pages or renumbers the rest.
    auto output = base;
    const auto mapping = core::matchReviewPages(base.names(), patch.names());
    int replaced = 0;
    for (int i = 0; i < base.pages.size(); ++i) {
        const auto j = mapping.at(i).b;
        if (j < 0)
            continue;
        if (patch.pages.at(j).size.isEmpty() || patch.pages.at(j).digest.isEmpty())
            return std::unexpected(mismatch());
        output.pages[i] = patch.pages.at(j);
        ++replaced;
    }
    if (replaced != patch.pages.size() || replaced == 0)
        return std::unexpected(
            tr("Some patch images have no unique match. Use matching file names or load a full set."));
    output.singleFile = false;
    output.title = patch.title;
    output.layers.clear();
    output.patches.append(patch.origin);
    if (output.patches.size() > ReviewSource::maxPatches)
        return std::unexpected(tr("Load a full set before adding more patches."));
    return output;
}

ReviewRevision ReviewRevision::plan(const ReviewRecord::Snapshot& old, const ReviewSource& original,
                                    ReviewSource incoming, bool patch, bool importing)
{
    ReviewRevision plan;
    const auto fail = [](const QString& why) {
        ReviewRevision failed;
        failed.error = why;
        return failed;
    };
    if (patch) {
        auto combined = overlay(old.b, incoming);
        if (!combined)
            return fail(combined.error());
        incoming = std::move(*combined);
    }
    const auto a = bindPages(old.a, original);
    if (a.size() != original.pages.size())
        return fail(mismatch());
    for (int i = 0; i < a.size(); ++i) {
        if (a.at(i) < 0 || !(same(old.a.pages.at(i), original.pages.at(a.at(i))) ||
                             (old.a.pages.at(i).digest.isEmpty() && original.pages.at(a.at(i)).digest.isEmpty() &&
                              old.a.pages.at(i).name == original.pages.at(a.at(i)).name)))
            return fail(mismatch());
    }
    auto b = bindPages(old.b, incoming);
    if (patch)
        for (int i = 0; i < b.size(); ++i)
            b[i] = i;
    if (importing && std::ranges::none_of(b, [](int index) { return index >= 0; }))
        return fail(mismatch());
    if (incoming.pages.isEmpty() || incoming.pages.size() > ReviewSource::limit)
        return fail(mismatch());
    auto& next = plan.state;
    next.nextNumber = old.state.nextNumber;
    next.rows.reserve(original.pages.size());
    for (int i = 0; i < original.pages.size(); ++i)
        next.rows.append(ReviewRow{i});
    QSet<int> used, known;
    QHash<int, int> issueCounts;
    for (auto issue : old.state.issues) {
        if (issue.missing())
            issue.image = a.at(issue.image);
        else if (!issue.detached()) {
            const auto& prior = old.b.pages.at(issue.image);
            issue.image = b.at(issue.image);
            if (!issue.previous && (issue.detached() || !same(prior, incoming.pages.at(issue.image)))) {
                if (prior.digest.size() != 32)
                    return fail(mismatch());
                issue.previous = core::ReviewIssue::Evidence{prior.name, prior.digest, issue.region};
            }
            if (!issue.detached())
                ++issueCounts[issue.image];
        }
        next.issues.append(issue);
    }
    const auto add = [&](QString kind, QString name, int count, bool approved, bool missing = false) {
        const auto detail = count ? tr("%1 issues").arg(count) : approved ? tr("Previously passed") : QString{};
        plan.changes.append(QVariantMap{{"kind", kind}, {"name", name}, {"detail", detail}, {"missing", missing}});
    };
    int unchanged = 0;
    for (const auto& row : old.state.rows) {
        const int i = a.value(row.a, -1), j = b.value(row.b, -1);
        if (i >= 0 && j >= 0) {
            next.rows[i] = {i, j, row.basis};
            used.insert(j);
        }
        if (j >= 0)
            known.insert(j);
        const ReviewRow target{i, j};
        const bool passed = old.state.passed.contains(row.a);
        const bool wasPending = old.state.recheck.contains(ReviewState::key(row));
        if (wasPending && (i >= 0 || j >= 0))
            next.recheck.insert(ReviewState::key(target));
        if (row.b < 0)
            continue;
        const auto& prior = old.b.pages.at(row.b);
        if (j < 0) {
            add(tr("Missing"), prior.name, 0, passed, true);
            if (i >= 0)
                next.recheck.insert(i);
            continue;
        }
        const auto& page = incoming.pages.at(j);
        if (same(prior, page)) {
            ++unchanged;
            if (passed)
                next.passed.insert(i, j);
            if (prior.name != page.name)
                add(tr("Renamed"), prior.name + " → " + page.name, issueCounts.value(j), passed);
        }
        else {
            add(tr("Changed"), page.name, issueCounts.value(j), passed);
            next.recheck.insert(ReviewState::key(target));
        }
    }
    // Only new files may fill holes; never undo an explicit manual unpair.
    const auto automatic = core::matchReviewPages(original.names(), incoming.names());
    for (auto& row : next.rows) {
        const auto candidate = automatic.at(row.a);
        if (row.b < 0 && candidate.b >= 0 && !known.contains(candidate.b)) {
            row = candidate;
            used.insert(row.b);
        }
    }
    for (int j = 0; j < incoming.pages.size(); ++j)
        if (!used.contains(j))
            next.rows.append({-1, j});
    for (int index = 0; index < next.rows.size(); ++index) {
        const auto& row = next.rows.at(index);
        if (row.b >= 0 && !known.contains(row.b)) {
            add(tr("Added"), incoming.pages.at(row.b).name, 0, false);
            next.recheck.insert(ReviewState::key(row));
        }
        if (plan.first < 0 && next.recheck.contains(ReviewState::key(row)))
            plan.first = index;
    }
    if (!next.valid(static_cast<int>(original.pages.size()), static_cast<int>(incoming.pages.size())))
        return fail(mismatch());
    plan.summary = tr("%1 to recheck · %2 unchanged").arg(next.recheck.size()).arg(unchanged);
    if (importing)
        plan.summary += QStringLiteral("  |  ") + tr("%1 issues").arg(next.issues.size());
    incoming.layers.clear();
    plan.result = std::move(incoming);
    return plan;
}
} // namespace labelqt::services
