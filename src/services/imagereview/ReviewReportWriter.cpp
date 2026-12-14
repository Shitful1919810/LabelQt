#include "ReviewReportWriter.h"
#include "FeedbackImage.h"
#include <QPainter>
#include <QRegion>
#include <algorithm>

namespace labelqt::services {
namespace {
QRect markerBox(const QRectF& r, QSize size)
{
    QRect region(qRound(r.x() * size.width()), qRound(r.y() * size.height()), qRound(r.width() * size.width()),
                 qRound(r.height() * size.height()));
    if (region.isNull())
        region.adjust(-24, -24, 24, 24);
    return region;
}
// Expand in image pixels, not normalized coordinates. At a page edge shift the crop instead of
// cutting the requested context in half. Exceptionally long selections retain the entire region.
QRectF detailCrop(const QRectF& region, QSize size, bool paired)
{
    const double aspect = paired ? 1.18 : 1.64;
    const auto w = size.width(), h = size.height();
    const double height =
        std::max({region.height() * h * 1.35, region.width() * w * 1.35 / aspect, qMin(w / aspect, double(h)) * .34});
    const double dx = qMin(1., height * aspect / w), dy = qMin(1., height / h);
    return {qBound(0., region.center().x() - dx / 2, 1. - dx), qBound(0., region.center().y() - dy / 2, 1. - dy), dx,
            dy};
}
} // namespace
std::optional<ReportPageView::Tile> ReportPageView::tile(const ReviewReportEntry& entry) const
{
    Tile t;
    if (!entry.original && (annotated || !entry.result))
        return t;
    const auto crop =
        entry.issue.missing() ? QRectF(0, 0, 1, 1) : detailCrop(entry.issue.region, result.size(), entry.original);
    if (!annotated && entry.result) {
        t.b = FeedbackImage::tile(result, crop, 940);
        if (t.b.isNull())
            return {};
        FeedbackImage::mark(t.b, crop, entry.issue, true);
    }
    if (entry.original) {
        t.a = FeedbackImage::tile(original, crop, 780);
        if (t.a.isNull())
            return {};
    }
    return t;
}

bool ReportPageView::buildOverview(const ImageReviewReportService::Canceled& canceled)
{
    overview = FeedbackImage::tile(result, {0, 0, 1, 1}, 1600, 2200);
    if (overview.isNull())
        return false;
    const QSize size = overview.size();
    QRegion occupied;
    QRegion regions;
    for (const auto& entry : page.entries) {
        if (canceled && canceled())
            return false;
        if (!entry.result)
            continue;
        regions += markerBox(entry.issue.region, size);
        FeedbackImage::mark(overview, {0, 0, 1, 1}, entry.issue, true);
    }
    // Draw badges last so another rectangle cannot paint across a number.
    QPainter p(&overview);
    p.setRenderHint(QPainter::Antialiasing);
    QFont font;
    font.setBold(true);
    font.setPixelSize(47);
    p.setFont(font);
    for (const auto& entry : page.entries) {
        if (canceled && canceled())
            return false;
        if (!entry.result)
            continue;
        const auto& issue = entry.issue;
        const QRect box = markerBox(issue.region, size);
        const auto text = QString::number(issue.number);
        const int w = qMax(80, p.fontMetrics().horizontalAdvance(text) + 24), h = 78;
        const auto left = box.left() - w - 14, right = box.right() + 14;
        QRect badge;
        int bestScore = -1;
        for (auto pos : {QPoint(left, box.top()), QPoint(right, box.top()), QPoint(box.left(), box.top() - h - 14),
                         QPoint(box.left(), box.bottom() + 14), QPoint(left, box.bottom() - h),
                         QPoint(right, box.bottom() - h), box.topLeft()}) {
            QRect candidate(pos, QSize(w, h));
            if (!overview.rect().contains(candidate))
                continue;
            const int score = (occupied.intersects(candidate) ? 0 : 2) + (regions.intersects(candidate) ? 0 : 1);
            if (score > bestScore) {
                bestScore = score;
                badge = candidate;
            }
            if (score == 3)
                break;
        }
        if (badge.isNull())
            badge = QRect(qBound(0, box.x(), qMax(0, size.width() - w)), qBound(0, box.y(), qMax(0, size.height() - h)),
                          w, h);
        occupied += badge.adjusted(-6, -6, 6, 6);
        p.setPen(QPen(Qt::white, 5));
        p.setBrush(issue.resolved ? QColor("#087663") : QColor("#d44621"));
        p.drawRoundedRect(badge, 10, 10);
        p.setPen(Qt::white);
        p.drawText(badge, Qt::AlignCenter, text);
    }
    return true;
}
} // namespace labelqt::services
