#pragma once
#include <QStringList>
#include <QVector>

namespace labelqt::core {

enum class MatchBasis { Path, Stem, Manual, Unmatched };
struct ReviewRow {
    int a{-1};
    int b{-1};
    MatchBasis basis{MatchBasis::Unmatched};
    bool operator==(const ReviewRow&) const = default;
};

// Every source occurs exactly once. A rows stay in source order; unused B rows follow in B order.
using ReviewMapping = QVector<ReviewRow>;
ReviewMapping matchReviewPages(const QStringList& original, const QStringList& result);
// Old index -> new index. Exact identity wins over an unchanged filename with different bytes.
QList<int> bindReviewImages(const QStringList& oldNames, const QList<QByteArray>& oldDigests, const QStringList& names,
                            const QList<QByteArray>& digests);
bool validReviewMapping(const ReviewMapping& rows, int originals, int results);
// An occupied candidate is detached, never dropped. A range stops before another manual decision.
ReviewMapping pairReviewPages(const ReviewMapping& rows, int row, int candidate, int count = 1);
} // namespace labelqt::core
