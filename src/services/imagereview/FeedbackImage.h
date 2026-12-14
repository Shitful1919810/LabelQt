#pragma once
#include "ReviewSource.h"
#include "core/imagereview/ReviewState.h"
#include <optional>

namespace labelqt::services {
struct FeedbackImage {
    ReviewPage page;
    std::optional<ReviewPage> original;
    core::ReviewIssue issue;
    QString category;
    QByteArray render() const;
};
} // namespace labelqt::services
