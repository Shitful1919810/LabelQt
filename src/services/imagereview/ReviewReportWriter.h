#pragma once
#include "ImageReviewReportService.h"
#include <memory>

namespace labelqt::services {
// A page is consumed synchronously while its verified images are alive. Never accumulate a book of tiles.
struct ReportPageView {
    const ReviewReportPage& page;
    const QImage& original;
    const QImage& result;
    QString heading, name, totals;
    QImage overview;
    int columns{};
    bool annotated{};
    struct Tile {
        QImage a, b;
    };
    std::optional<Tile> tile(const ReviewReportEntry& entry) const;
    bool buildOverview(const ImageReviewReportService::Canceled& canceled);
};

class ReviewReportWriter {
public:
    static std::unique_ptr<ReviewReportWriter> pdf(QIODevice& device);
    static std::unique_ptr<ReviewReportWriter> html(QIODevice& device);
    virtual ~ReviewReportWriter() = default;
    virtual bool begin(const ReviewReportContent& content) = 0;
    virtual bool page(const ReportPageView& view, const ImageReviewReportService::Canceled& canceled) = 0;
    virtual bool finish() = 0;
};
} // namespace labelqt::services
