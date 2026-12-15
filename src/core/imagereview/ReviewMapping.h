#pragma once
#include <QStringList>
#include <QVector>

namespace labelqt::core {

// Manual decisions from older records are protected. New edits are movable until pinned.
enum class MatchBasis { Path, Stem, Manual, Unmatched, Adjusted, Number, Order };
struct ReviewRow {
    int a{-1};
    int b{-1};
    MatchBasis basis{MatchBasis::Unmatched};
    bool operator==(const ReviewRow&) const = default;
};

// Every source occurs exactly once. A rows stay in source order; unused B rows follow in B order.
using ReviewMapping = QVector<ReviewRow>;
ReviewMapping matchReviewPages(const QStringList& original, const QStringList& result);
// Only for first-time pairing. Never infer identity for patches, issues or saved approvals.
ReviewMapping initialReviewMapping(const QStringList& original, const QStringList& result);
// Old index -> new index. Exact identity wins over an unchanged filename with different bytes.
QList<int> bindReviewImages(const QStringList& oldNames, const QList<QByteArray>& oldDigests, const QStringList& names,
                            const QList<QByteArray>& digests);
bool validReviewMapping(const ReviewMapping& rows, int originals, int results);
struct PairRange {
    int count{};
    int blockedBy{-1}; // A index of the protected pair, including when B is reached first.
};
PairRange reviewPairRange(const ReviewMapping& rows, int a, int b);
ReviewMapping pairReviewPages(const ReviewMapping& rows, int a, int b, int count = 1, bool exchange = false);
ReviewMapping unpairReviewPages(const ReviewMapping& rows, const QList<int>& originals);
ReviewMapping fillReviewGaps(const ReviewMapping& rows, const ReviewMapping& matches);
} // namespace labelqt::core
