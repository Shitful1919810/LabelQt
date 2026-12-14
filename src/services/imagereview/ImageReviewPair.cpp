#include "ImageReviewPair.h"
#include "services/label/LabelVisibility.h"

#include <QScopedValueRollback>
#include <algorithm>
#include <cmath>
#include <utility>

namespace labelqt::services {
namespace {
double boundedZoom(double zoom)
{
    return std::clamp(zoom, 0.1, 8.0);
}
} // namespace

void ReviewViewport::moveTo(QPointF center, double zoom)
{
    if (!std::isfinite(center.x()) || !std::isfinite(center.y()) || !std::isfinite(zoom))
        return;
    center = {std::clamp(center.x(), 0.0, 1.0), std::clamp(center.y(), 0.0, 1.0)};
    zoom = boundedZoom(zoom);
    if (m_center == center && m_zoom == zoom)
        return;
    m_center = center;
    m_zoom = zoom;
    emit changed();
}

void ReviewViewport::zoomAt(QPointF anchor, QPointF offset, double zoom, QSizeF displayedSize)
{
    if (displayedSize.isEmpty())
        return;
    const auto size = displayedSize * (boundedZoom(zoom) / m_zoom);
    moveTo(anchor - QPointF(offset.x() / size.width(), offset.y() / size.height()), zoom);
}

void ReviewViewport::fitWidth(QSizeF image, QSizeF pane)
{
    const auto visible =
        image.isEmpty() || pane.isEmpty() ? 1.0 : pane.height() * image.width() / (pane.width() * image.height());
    moveTo({0.5, 0.5 * std::min(1.0, visible)}, 1.0);
}

ImageReviewPair::ImageReviewPair()
{
    for (auto* view : {&m_original, &m_result})
        connect(view, &ReviewViewport::changed, this, [this, view] {
            if (m_updatingViews)
                return;
            QScopedValueRollback updating(m_updatingViews, true);
            syncFrom(*view);
            emit viewportAdjusted();
        });
}

void ImageReviewPair::syncFrom(const ReviewViewport& source)
{
    // Copy the exact pose, never the rounded scroll-bar positions of the receiving view.
    if (!m_linked)
        return;
    auto& target = &source == &m_original ? m_result : m_original;
    target.moveTo(source.center(), source.zoom());
}

bool ImageReviewPair::similarAspect() const
{
    return similarAspect(m_a, m_b);
}

bool ImageReviewPair::similarAspect(QSizeF first, QSizeF second)
{
    if (first.isEmpty() || second.isEmpty())
        return false;
    const double a = first.width() * second.height(), b = second.width() * first.height();
    // Allow rounding when downscaling or re-encoding a page.
    return std::abs(a - b) <= 0.01 * std::max(a, b);
}

void ImageReviewPair::setOriginalPinned(bool original)
{
    if (m_originalPinned == original && !m_peeking)
        return;
    m_originalPinned = original;
    m_peeking = false;
    emit comparisonChanged();
}

void ImageReviewPair::setPeeking(bool held)
{
    if (held == m_peeking || (held && !ready()))
        return;
    m_peeking = held;
    emit comparisonChanged();
}

void ImageReviewPair::setImageSizes(QSizeF a, QSizeF b, QSizeF pane)
{
    if (m_a == a && m_b == b)
        return;
    setPeeking(false);
    {
        QScopedValueRollback initializing(m_updatingViews, true);
        // Keep the side already on screen authoritative when the other decoder finishes.
        const bool keepResult = m_b == b && !b.isEmpty();
        if (m_a != a)
            m_original.fitWidth(a, pane);
        if (m_b != b)
            m_result.fitWidth(b, pane);
        m_a = a;
        m_b = b;
        m_linked = similarAspect();
        syncFrom(keepResult ? m_result : m_original);
    }
    emit linkChanged();
}

void ImageReviewPair::setLinked(bool linked)
{
    setLinkedFrom(linked, &m_original);
}

void ImageReviewPair::setLinkedFrom(bool linked, ReviewViewport* source)
{
    if (!ready() || linked == m_linked || (source != &m_original && source != &m_result))
        return;
    m_linked = linked;
    syncFrom(*source);
    emit linkChanged();
}

void ImageReviewPair::fitView(ReviewViewport* view, QSizeF pane)
{
    if (view == &m_original)
        m_original.fitWidth(m_a, pane);
    else if (view == &m_result)
        m_result.fitWidth(m_b, pane);
}

void ImageReviewPair::fitWidth(QSizeF pane)
{
    fitView(&m_original, pane);
    if (!m_linked)
        fitView(&m_result, pane);
}

void ImageReviewPair::setLabels(QVector<core::Label> labels, QStringList groups, bool resetFilter)
{
    m_labels = std::move(labels);
    const bool newGroups = resetFilter || m_groups != groups;
    if (newGroups) {
        m_groups = std::move(groups);
        m_filter = m_groups;
        m_showLabels = false;
    }
    refreshLabels();
    if (newGroups)
        emit groupsChanged();
}

void ImageReviewPair::setShowLabels(bool show)
{
    if (m_showLabels == show || (show && m_groups.isEmpty()))
        return;
    m_showLabels = show;
    refreshLabels();
}

void ImageReviewPair::setFilter(QStringList groups)
{
    m_filter.clear();
    for (const auto& group : m_groups)
        if (groups.contains(group))
            m_filter.append(group);
    refreshLabels();
}

void ImageReviewPair::refreshLabels()
{
    m_visible =
        m_showLabels ? LabelVisibility::sourceIndexes(m_labels, {m_filter.cbegin(), m_filter.cend()}) : QVector<int>{};
    m_row = -1;
    emit labelsChanged();
    emit selectionChanged();
}

QString ImageReviewPair::selectedKey() const
{
    return m_row < 0 ? QString{} : m_labels.at(sourceIndex()).id().toString(QUuid::WithoutBraces);
}

QString ImageReviewPair::selectedText() const
{
    return m_row < 0 ? QString{} : m_labels.at(sourceIndex()).text();
}

void ImageReviewPair::select(const QString& key)
{
    const QUuid id(key);
    m_row = -1;
    for (int i = 0; !id.isNull() && i < count(); ++i)
        if (m_labels.at(m_visible.at(i)).id() == id) {
            m_row = i;
            break;
        }
    emit selectionChanged();
}

void ImageReviewPair::locate(int row, QSizeF pane)
{
    if (row < 0 || row >= count())
        return;
    m_row = row;
    auto center = m_labels.at(sourceIndex()).position();
    // Only automatic jumps avoid empty margins. Manual pan and zoom keep their exact anchor.
    if (!m_a.isEmpty() && !pane.isEmpty()) {
        const auto displayed = m_a * (pane.width() * m_original.zoom() / m_a.width());
        const auto constrain = [](double position, double visibleFraction) {
            const double half = 0.5 * std::min(1.0, visibleFraction);
            return std::clamp(position, half, 1.0 - half);
        };
        center = {constrain(center.x(), pane.width() / displayed.width()),
                  constrain(center.y(), pane.height() / displayed.height())};
    }
    m_original.moveTo(center, m_original.zoom());
    emit selectionChanged();
}

} // namespace labelqt::services
