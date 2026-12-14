#pragma once
#include "ReviewRecord.h"
#include <QFileInfo>
#include <QImage>
#include <functional>
#include <optional>

namespace labelqt::services {
enum class ReviewReportLayout { Annotated, Details };
struct ReviewReportEntry {
    core::ReviewIssue issue;
    QString category, status, name, translation, warning;
    QString caption() const
    {
        return QStringLiteral("#%1   %2   ·   %3").arg(issue.number).arg(category, status);
    }
    bool result{}, original{};
};
struct ReviewReportPage {
    int row{};
    ReviewPage a, b;
    QList<ReviewReportEntry> entries;
};
struct ReviewReportContent {
    QString title, filters, summary;
    QList<ReviewReportPage> pages;
    ReviewReportLayout layout{ReviewReportLayout::Annotated};
    bool annotated() const
    {
        return layout == ReviewReportLayout::Annotated;
    }
    bool overview{}, original{};
    int count{};
    QStringList warnings;
};
struct ImageReviewReportService {
    Q_DECLARE_TR_FUNCTIONS(ImageReviewReportService)
public:
    using Canceled = std::function<bool()>;
    using Status = std::expected<void, QString>;
    enum class Format { Pdf, Html };
    static Status check(ReviewReportContent& content, const Canceled& canceled);
    static Status save(const QString& path, const ReviewReportContent& content, Format format, bool allowPlaceholders,
                       const Canceled& canceled, const std::optional<QFileInfo>& replacement = {});
};
} // namespace labelqt::services
