#include "ui/canvas/CanvasLabelItems.h"
#include "ui/widgets/WorkspaceTools.h"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QStringList>
#include <QTextBoundaryFinder>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr int markerType = QGraphicsItem::UserType + 100;

QStringList softWrappedHtmlLines(const QString& line, int maxLineCharacters)
{
    const int wrapThreshold = std::max(1, maxLineCharacters);
    if (line.isEmpty()) {
        return {QStringLiteral("&nbsp;")};
    }

    QStringList wrappedLines;
    QString currentLine;
    int currentLength = 0;
    qsizetype clusterStart = 0;
    QTextBoundaryFinder finder(QTextBoundaryFinder::Grapheme, line);
    for (qsizetype clusterEnd = finder.toNextBoundary(); clusterEnd != -1; clusterEnd = finder.toNextBoundary()) {
        currentLine += line.sliced(clusterStart, clusterEnd - clusterStart);
        clusterStart = clusterEnd;
        ++currentLength;
        if (currentLength >= wrapThreshold) {
            wrappedLines.append(currentLine.toHtmlEscaped());
            currentLine.clear();
            currentLength = 0;
        }
    }
    if (!currentLine.isEmpty()) {
        wrappedLines.append(currentLine.toHtmlEscaped());
    }
    return wrappedLines;
}

QString htmlEscapedWithSoftWrapAndNewlineMarkers(QString text, int maxLineCharacters)
{
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(QLatin1Char('\r'), QLatin1Char('\n'));

    const QStringList lines = text.split(QLatin1Char('\n'));
    QString html;
    for (qsizetype i = 0; i < lines.size(); ++i) {
        if (!html.isEmpty()) {
            html += QStringLiteral("<br/>");
        }

        html += softWrappedHtmlLines(lines.at(i), maxLineCharacters).join(QStringLiteral("<br/>"));
        if (i + 1 < lines.size()) {
            html += QStringLiteral("\u2009↵");
        }
    }
    return html;
}
} // namespace

int canvasLabelMarkerItemType()
{
    return markerType;
}

QString canvasLabelBubbleHtml(int displayNumber, const QString& text, const QColor& color, int maxLineCharacters)
{
    return QStringLiteral("<table border=\"0\" cellspacing=\"0\" cellpadding=\"0\" style=\"border-collapse:collapse;\">"
                          "<tr>"
                          "<td valign=\"top\" style=\"white-space:nowrap;padding-right:6px;"
                          "color:%1;font-weight:600;\">#%2:</td>"
                          "<td valign=\"top\">%3</td>"
                          "</tr>"
                          "</table>")
        .arg(color.name(), QString::number(displayNumber),
             htmlEscapedWithSoftWrapAndNewlineMarkers(text, maxLineCharacters));
}

CanvasLabelMarkerItem::CanvasLabelMarkerItem(int labelIndex, int displayNumber, bool selected,
                                             labelqt::core::LabelGroupStyle style, QGraphicsItem* parent)
    : QGraphicsItem(parent), m_labelIndex(labelIndex), m_displayNumber(displayNumber), m_selected(selected),
      m_style(std::move(style))
{
    setFlag(QGraphicsItem::ItemIgnoresTransformations);
    setZValue(10.0);
}

int CanvasLabelMarkerItem::type() const
{
    return markerType;
}

int CanvasLabelMarkerItem::labelIndex() const noexcept
{
    return m_labelIndex;
}

QRectF CanvasLabelMarkerItem::boundingRect() const
{
    const double radius = m_style.markerDiameter / 2.0;
    return QRectF(-radius, -radius, m_style.markerDiameter, m_style.markerDiameter);
}

void CanvasLabelMarkerItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*)
{
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setPen(QPen(m_selected ? QColor(46, 103, 230) : Qt::white, m_selected ? 3.0 : 1.5,
                         Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
    painter->setBrush(m_style.groupColor.isValid() ? m_style.groupColor : Qt::black);
    const QRectF shapeRect = boundingRect().adjusted(1.0, 1.0, -1.0, -1.0);
    painter->drawPath(workspaceui::markerPath(shapeRect, m_style.markerShape));

    painter->setPen(Qt::white);
    QFont font = painter->font();
    font.setPointSizeF(m_style.fontPointSize);
    font.setBold(true);
    painter->setFont(font);
    const QString number = QString::number(m_displayNumber);
    // Fit the actual ink, including multi-digit labels, inside the numbered badge.
    using labelqt::core::MarkerShape;
    const bool diamond = m_style.markerShape == MarkerShape::Diamond;
    const bool shield = m_style.markerShape == MarkerShape::Shield;
    const auto ink = QFontMetricsF(font, painter->device()).tightBoundingRect(number);
    const auto available = std::max(1.0, shapeRect.width() - 2.0);
    const auto extent = diamond ? (ink.width() + ink.height()) / 1.18 : std::hypot(ink.width(), ink.height());
    const auto scale = std::min(1.0, available / std::max(1.0, extent));
    painter->save();
    if (shield)
        painter->translate(0, -shapeRect.height() * 0.07);
    painter->scale(scale, scale);
    painter->drawText(-ink.center(), number);
    painter->restore();
}

CanvasLabelTextBubbleItem::CanvasLabelTextBubbleItem(int displayNumber, QString text,
                                                     labelqt::core::LabelGroupStyle style, QFont bubbleFont,
                                                     double opacity, int maxLineCharacters, QGraphicsItem* parent)
    : QGraphicsItem(parent), m_displayNumber(displayNumber), m_text(std::move(text)), m_style(std::move(style)),
      m_bubbleFont(std::move(bubbleFont)), m_opacity(opacity), m_maxLineCharacters(std::max(1, maxLineCharacters))
{
    setFlag(QGraphicsItem::ItemIgnoresTransformations);
    setZValue(11.0);
    setAcceptedMouseButtons(Qt::NoButton);
    rebuildDocument();
    m_bounds = QRectF(QPointF(), m_document.size() + QSizeF(16, 12));
}

QRectF CanvasLabelTextBubbleItem::boundingRect() const
{
    return m_bounds;
}

void CanvasLabelTextBubbleItem::placeInViewport(const QRectF& viewport, QPointF marker)
{
    // Bubbles ignore the image transform. All offsets are viewport pixels relative to the marker.
    const auto area = viewport.adjusted(2, 2, -2, -2).translated(-marker);
    const double gap = m_style.markerDiameter / 2.0 + 8.0;
    const auto width = m_bounds.width();
    const auto height = m_bounds.height();
    QPointF offset(gap, -height / 2);
    if (viewport.contains(marker)) {
        if (offset.x() + width > area.right()) {
            if (-gap - width >= area.left())
                offset.setX(-gap - width);
            else {
                offset.setX(std::clamp(-width / 2, area.left(), std::max(area.left(), area.right() - width)));
                offset.setY(area.bottom() >= height + gap ? gap : -gap - height);
            }
        }
        offset.setY(std::clamp(offset.y(), area.top(), std::max(area.top(), area.bottom() - height)));
    }
    if (offset != m_bounds.topLeft()) {
        prepareGeometryChange();
        m_bounds.moveTopLeft(offset);
    }
}

void CanvasLabelTextBubbleItem::paint(QPainter* painter, const QStyleOptionGraphicsItem*, QWidget*)
{
    painter->setRenderHint(QPainter::Antialiasing, true);
    painter->setOpacity(m_opacity);
    const QPalette palette = QApplication::palette();
    painter->setPen(QPen(palette.color(QPalette::Mid), 1.0));
    painter->setBrush(palette.color(QPalette::ToolTipBase));
    painter->drawRoundedRect(boundingRect(), 3.0, 3.0);

    painter->save();
    painter->translate(boundingRect().topLeft() + QPointF(8.0, 6.0));
    QAbstractTextDocumentLayout::PaintContext context;
    context.palette.setColor(QPalette::Text, palette.color(QPalette::ToolTipText));
    m_document.documentLayout()->draw(painter, context);
    painter->restore();
}

void CanvasLabelTextBubbleItem::rebuildDocument()
{
    const QColor color = m_style.groupColor.isValid() ? m_style.groupColor : QColor(Qt::black);
    m_document.setDefaultFont(m_bubbleFont);
    m_document.setDocumentMargin(0.0);
    m_document.setHtml(canvasLabelBubbleHtml(m_displayNumber, m_text, color, m_maxLineCharacters));
}
