#include "ReviewCanvas.h"
#include <QMouseEvent>
#include <QScrollBar>
#include <QWheelEvent>
#include <cmath>

ReviewCanvas::ReviewCanvas(labelqt::services::ReviewViewport& view, QWidget* parent) : ImageCanvas(parent), m_view(view)
{
    setReadOnly(true);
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
    // The pair owns resize anchoring. Never schedule an editor resize restore on top of it.
    QGraphicsView::resizeEvent(event);
    projectView();
}

void ReviewCanvas::mouseMoveEvent(QMouseEvent* event)
{
    const auto scrollPosition = [this] { return QPoint(horizontalScrollBar()->value(), verticalScrollBar()->value()); };
    const auto before = scrollPosition();
    ImageCanvas::mouseMoveEvent(event);
    const auto delta = scrollPosition() - before;
    if (!m_size.isEmpty() && !delta.isNull()) {
        const auto size = m_size * transform().m11();
        m_view.moveTo(m_view.center() + QPointF(delta.x() / size.width(), delta.y() / size.height()), m_view.zoom());
        projectView();
    }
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
