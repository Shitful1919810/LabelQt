#pragma once
#include "ReviewMapping.h"
#include <QHash>
#include <QRectF>
#include <QSet>
#include <QUuid>
#include <optional>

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
    // First version of the marked image, retained when the target changes or disappears.
    struct Evidence {
        QString name;
        QByteArray digest;
        QRectF region;
        bool operator==(const Evidence&) const = default;
    };
    std::optional<Evidence> previous{};
    bool detached() const
    {
        return image < 0;
    }
    bool missing() const
    {
        return category == Missing;
    }
    bool belongs(const ReviewRow& row) const
    {
        return !detached() && image == (missing() ? row.a : row.b);
    }
    bool valid() const;
    bool operator==(const ReviewIssue&) const = default;
};

struct ReviewState {
    ReviewMapping rows;
    QList<ReviewIssue> issues;
    QHash<int, int> passed;
    QSet<int> recheck;
    // A pages keep their identity when manually paired; a B-only row uses the negative space.
    static int key(const ReviewRow& row)
    {
        return row.a >= 0 ? row.a : ~row.b;
    }
    int nextNumber{1};
    bool operator==(const ReviewState&) const = default;
    bool valid(int originals, int results) const;
    bool blocked(const ReviewRow& row) const;
    QVector<int> issueRows() const;
    void remap(ReviewMapping mapping);
    bool put(ReviewIssue issue, const ReviewRow& row);
};
} // namespace labelqt::core
