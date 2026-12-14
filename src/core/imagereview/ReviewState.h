#pragma once
#include "ReviewMapping.h"
#include <QHash>
#include <QRectF>
#include <QUuid>

namespace labelqt::core {
// Image indexes refer to the immutable source inventories, never a displayed row.
// A missing-result issue is anchored to A; all other annotations belong to B.
struct ReviewIssue {
    enum Category { Omission, Typo, Layout, Retouch, Font, Other, Missing };
    QUuid id;
    int number{};
    int image{-1};
    int category{};
    QRectF region;
    QString note;
    bool resolved{};
    bool missing() const
    {
        return category == Missing;
    }
    bool belongs(const ReviewRow& row) const
    {
        return image == (missing() ? row.a : row.b);
    }
    bool valid() const;
    bool operator==(const ReviewIssue&) const = default;
};

struct ReviewState {
    ReviewMapping rows;
    QList<ReviewIssue> issues;
    QHash<int, int> passed;
    int nextNumber{1};
    bool operator==(const ReviewState&) const = default;
    bool valid(int originals, int results) const;
    bool blocked(const ReviewRow& row) const;
    void remap(ReviewMapping mapping);
    bool put(ReviewIssue issue, const ReviewRow& row);
};
} // namespace labelqt::core
