#pragma once
#include "ReviewSource.h"
#include "core/imagereview/ReviewState.h"
#include <QImage>
#include <optional>

namespace labelqt::services {
struct FeedbackImage {
    ReviewPage page;
    std::optional<ReviewPage> original;
    core::ReviewIssue issue;
    QString category;
    static constexpr qint64 maxFileBytes = 48LL * 1024 * 1024;
    static QImage load(const ReviewPage& page);
    static QRectF context(QRectF region, QSize size);
    static QImage tile(const QImage& source, QRectF crop, int width, int height = 1000);
    static void mark(QImage& tile, QRectF crop, const core::ReviewIssue& issue, bool distinguishStatus = false);
    QByteArray render() const;
};
} // namespace labelqt::services
