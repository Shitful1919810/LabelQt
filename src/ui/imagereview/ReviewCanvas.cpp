#include "ReviewCanvas.h"
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>
#include <cmath>

void ReviewPanGesture::begin(ReviewCanvas* canvas, const QMouseEvent& event)
{
    m_lastGlobal = event.globalPosition();
    m_button = event.button();
    transferTo(canvas);
}

void ReviewPanGesture::transferTo(ReviewCanvas* canvas)
{
    if (m_button == Qt::NoButton || m_target == canvas)
        return;
    auto previous = m_target;
    m_target = canvas;
    if (previous)
        previous->updatePointer();
    if (m_target)
        m_target->updatePointer();
}

bool ReviewPanGesture::move(const QMouseEvent& event)
{
    if (!m_target)
        return false;
    if (!(event.buttons() & m_button)) {
        cancel();
        return false;
    }
    const auto delta = m_lastGlobal - event.globalPosition();
    m_lastGlobal = event.globalPosition();
    m_target->panBy(delta);
    return true;
}

bool ReviewPanGesture::release(Qt::MouseButton button)
{
    if (button != m_button)
        return false;
    cancel();
    return true;
}

void ReviewPanGesture::cancel()
{
    transferTo(nullptr);
    m_button = Qt::NoButton;
}

ReviewCanvas::ReviewCanvas(labelqt::services::ReviewViewport& view, ReviewPanGesture& pan, QWidget* parent)
    : ImageCanvas(parent), m_pan(pan), m_view(view)
{
    setReadOnly(true);
    setDragMode(QGraphicsView::NoDrag);
    updatePointer();
    setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    connect(&view, &labelqt::services::ReviewViewport::changed, this, &ReviewCanvas::projectView);
}

void ReviewCanvas::display(const QString& path, const QImage& image, const QVector<labelqt::core::Label>& labels)
{
    m_size = image.deviceIndependentSize();
    setImage(path, image, labels);
    projectView();
}

void ReviewCanvas::projectView()
{
    if (m_size.isEmpty() || viewport()->width() <= 0)
        return;
    const double factor = viewport()->width() * m_view.zoom() / m_size.width();
    setTransform(QTransform::fromScale(factor, factor));
    updateScenePadding();
    centerOn(m_size.width() * m_view.center().x(), m_size.height() * m_view.center().y());
}

void ReviewCanvas::resizeEvent(QResizeEvent* event)
{
    cancelRegion();
    // The pair owns resize anchoring. Never schedule an editor resize restore on top of it.
    QGraphicsView::resizeEvent(event);
    projectView();
}

void ReviewCanvas::mouseMoveEvent(QMouseEvent* event)
{
    if (m_origin) {
        if (!(event->buttons() & Qt::LeftButton)) {
            cancelRegion();
            return;
        }
        m_end = normalized(event->pos());
        viewport()->update();
        return;
    }
    if (!m_pan.move(*event))
        ImageCanvas::mouseMoveEvent(event);
}

void ReviewCanvas::keyPressEvent(QKeyEvent* event)
{
    const auto position = [this] { return QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value()); };
    const auto before = position();
    ImageCanvas::keyPressEvent(event);
    const auto delta = position() - before;
    if (!delta.isNull()) {
        panBy(delta);
        // Restore the projected position even when the continuous centre was already at its limit.
        projectView();
    }
}

void ReviewCanvas::panBy(QPointF delta)
{
    const auto size = m_size * transform().m11();
    if (!size.isEmpty() && !delta.isNull())
        m_view.moveTo(m_view.center() + QPointF(delta.x() / size.width(), delta.y() / size.height()), m_view.zoom());
}

void ReviewCanvas::wheelEvent(QWheelEvent* event)
{
    if (m_size.isEmpty())
        return;
    const auto offset = event->position() - QRectF(viewport()->rect()).center();
    const auto size = m_size * transform().m11();
    const QPointF anchor = m_view.center() + QPointF(offset.x() / size.width(), offset.y() / size.height());
    const auto delta = event->angleDelta().y() ? event->angleDelta().y() : event->pixelDelta().y();
    m_view.zoomAt(anchor, offset, m_view.zoom() * std::pow(1.0015, delta), size);
    event->accept();
}

void ReviewCanvas::setAnnotations(const QVariantList& issues, bool marking)
{
    m_marking = marking;
    if (!marking)
        cancelRegion();
    updatePointer();
    m_marks.clear();
    for (const auto& item : issues) {
        const auto issue = item.toMap();
        m_marks.append({issue["region"].toRectF(), issue["number"].toInt()});
    }
    viewport()->update();
}
QPointF ReviewCanvas::normalized(QPoint point) const
{
    const auto pos = mapToScene(point);
    return {qBound(0., pos.x() / m_size.width(), 1.), qBound(0., pos.y() / m_size.height(), 1.)};
}
QRectF ReviewCanvas::box(const QRectF& r) const
{
    const auto rect = viewportTransform().mapRect(QRectF{r.x() * m_size.width(), r.y() * m_size.height(),
                                                         r.width() * m_size.width(), r.height() * m_size.height()});
    return rect.isNull() ? rect.adjusted(-10, -10, 10, 10) : rect;
}
QRect ReviewCanvas::badge(const Mark& mark) const
{
    const auto rect = box(mark.region);
    if (!rect.intersects(viewport()->rect()))
        return {};
    const int w = qMax(24, fontMetrics().horizontalAdvance(QString::number(mark.number)) + 12);
    return {qBound(0, qRound(rect.left()), qMax(0, viewport()->width() - w)),
            qBound(0, qRound(rect.top() < 25 ? rect.bottom() : rect.top() - 24), qMax(0, viewport()->height() - 24)), w,
            24};
}
void ReviewCanvas::paintEvent(QPaintEvent* event)
{
    ImageCanvas::paintEvent(event);
    if (m_size.isEmpty())
        return;
    QPainter p(viewport());
    p.setRenderHint(QPainter::Antialiasing);
    const QColor accent("#d9520c");
    for (const auto& mark : m_marks) {
        p.setPen(QPen(accent, 2));
        if (mark.region.isNull())
            p.drawEllipse(box(mark.region));
        else
            p.drawRect(box(mark.region));
        const auto tag = badge(mark);
        p.fillRect(tag, accent);
        p.setPen(Qt::white);
        p.drawText(tag, Qt::AlignCenter, QString::number(mark.number));
    }
    if (m_origin) {
        p.setPen(QPen(accent, 2, Qt::DashLine));
        p.setBrush(QColor(246, 102, 12, 30));
        p.drawRect(box(QRectF(*m_origin, m_end).normalized()));
    }
}
void ReviewCanvas::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && !m_size.isEmpty()) {
        if (m_marking) {
            if (QRectF(QPointF{}, m_size).contains(mapToScene(event->pos()))) {
                m_origin = normalized(event->pos());
                m_end = *m_origin;
            }
            return;
        }
        for (auto it = m_marks.crbegin(); it != m_marks.crend(); ++it)
            if (badge(*it).contains(event->pos())) {
                emit activated(it->number);
                return;
            }
    }
    if (!m_size.isEmpty() && (event->button() == Qt::LeftButton || event->button() == Qt::MiddleButton)) {
        setFocus(Qt::MouseFocusReason);
        hideHoveredLabelToolTip();
        m_pan.begin(this, *event);
        event->accept();
        return;
    }
    ImageCanvas::mousePressEvent(event);
}

void ReviewCanvas::mouseDoubleClickEvent(QMouseEvent* event)
{
    mousePressEvent(event);
}

void ReviewCanvas::updatePointer()
{
    viewport()->setCursor(m_pan.activeOn(this) ? Qt::ClosedHandCursor
                          : m_marking          ? Qt::CrossCursor
                                               : Qt::OpenHandCursor);
}

void ReviewCanvas::cancelRegion()
{
    if (m_origin) {
        m_origin.reset();
        viewport()->update();
    }
}

void ReviewCanvas::hideEvent(QHideEvent* event)
{
    cancelRegion();
    ImageCanvas::hideEvent(event);
}
void ReviewCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (m_pan.release(event->button())) {
        event->accept();
        return;
    }
    if (event->button() == Qt::LeftButton && m_marking) {
        if (m_origin && !m_size.isEmpty()) {
            auto rect = QRectF(*m_origin, normalized(event->pos())).normalized();
            if (!rect.isValid() || box(rect).width() < 4 || box(rect).height() < 4)
                rect = QRectF(*m_origin, QSizeF(0, 0));
            m_origin.reset();
            viewport()->update();
            emit selected(rect);
        }
        return;
    }
    ImageCanvas::mouseReleaseEvent(event);
}
