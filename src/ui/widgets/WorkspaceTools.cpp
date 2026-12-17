#include "WorkspaceTools.h"
#include "core/AppPreferences.h"
#include <QImageReader>
#include <QPainter>
#include <QShortcut>
#include <QTableView>
#include <QToolButton>

namespace workspaceui {

QPainterPath markerPath(const QRectF& rect, labelqt::core::MarkerShape shape)
{
    using labelqt::core::MarkerShape;
    QPainterPath path;
    switch (shape) {
    case MarkerShape::Circle:
        path.addEllipse(QRectF(0, 0, 1, 1));
        break;
    case MarkerShape::Square:
        path.addRect(QRectF(0, 0, 1, 1));
        break;
    case MarkerShape::Diamond:
        // Slightly bowed sides leave room for two digits at the default diameter.
        path.moveTo(0.5, 0);
        path.quadTo(0.84, 0.16, 1, 0.5);
        path.quadTo(0.84, 0.84, 0.5, 1);
        path.quadTo(0.16, 0.84, 0, 0.5);
        path.quadTo(0.16, 0.16, 0.5, 0);
        break;
    case MarkerShape::Hexagon:
        path.addPolygon(QPolygonF{{0.5, 0}, {1, 0.24}, {1, 0.76}, {0.5, 1}, {0, 0.76}, {0, 0.24}});
        break;
    case MarkerShape::Shield:
        path.moveTo(0, 0);
        path.lineTo(1, 0);
        path.lineTo(1, 0.48);
        path.quadTo(1, 0.8, 0.5, 1);
        path.quadTo(0, 0.8, 0, 0.48);
        break;
    }
    path.closeSubpath();
    return QTransform::fromTranslate(rect.x(), rect.y()).scale(rect.width(), rect.height()).map(path);
}

QIcon markerIcon(labelqt::core::MarkerShape shape, const QColor& color)
{
    QPixmap icon(48, 48);
    icon.fill(Qt::transparent);
    QPainter painter(&icon);
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillPath(markerPath(QRectF(5, 5, 38, 38), shape), color);
    painter.end();
    return QIcon(icon);
}

void drawGroupMarker(QPainter& painter, const QRectF& rect, const labelqt::core::LabelGroupStyle& style)
{
    painter.save();
    painter.setRenderHint(QPainter::Antialiasing);
    painter.fillPath(markerPath(rect, style.markerShape), style.groupColor);
    painter.restore();
}

QIcon icon(const QString& name, const QPalette& palette)
{
    QImageReader reader(QStringLiteral(":/icons/%1.svg").arg(name));
    reader.setScaledSize({48, 48});
    const auto mask = QPixmap::fromImage(reader.read());
    if (mask.isNull())
        return {};
    QIcon result;
    for (const auto mode : {QIcon::Normal, QIcon::Selected}) {
        auto pixmap = mask;
        QPainter painter(&pixmap);
        painter.setCompositionMode(QPainter::CompositionMode_SourceIn);
        painter.fillRect(pixmap.rect(),
                         palette.color(mode == QIcon::Selected ? QPalette::HighlightedText : QPalette::ButtonText));
        painter.end();
        result.addPixmap(pixmap, mode);
    }
    return result;
}

QToolButton* tool(QWidget* parent, const QString& name, const QString& text, bool caption)
{
    auto* button = new QToolButton(parent);
    button->ensurePolished();
    button->setText(text);
    button->setAccessibleName(text);
    button->setToolTip(text);
    button->setAutoRaise(true);
    button->setIcon(icon(name, button->palette()));
    button->setIconSize({19, 19});
    button->setMinimumSize(32, 32);
    button->setToolButtonStyle(button->icon().isNull() ? Qt::ToolButtonTextOnly
                               : caption               ? Qt::ToolButtonTextBesideIcon
                                                       : Qt::ToolButtonIconOnly);
    return button;
}

void styleTable(QTableView* table)
{
    table->setFrameShape(QFrame::NoFrame);
    table->setShowGrid(false);
    table->setAlternatingRowColors(true);
    // Keep text selection and menus at full contrast. Only data rows use the tinted selection.
    auto palette = table->palette();
    const auto accent = palette.highlight().color();
    const auto base = palette.base().color();
    const int weight = base.lightness() < 128 ? 40 : 12;
    auto mix = [weight](int a, int b) { return (a * weight + b * (100 - weight)) / 100; };
    const QColor selection(mix(accent.red(), base.red()), mix(accent.green(), base.green()),
                           mix(accent.blue(), base.blue()));
    for (auto group : {QPalette::Active, QPalette::Inactive}) {
        palette.setColor(group, QPalette::Highlight, selection);
        palette.setColor(group, QPalette::HighlightedText, palette.color(group, QPalette::Text));
    }
    table->setPalette(palette);
}

void bindRowNavigation(QTableView* table, RowActivation gesture, QObject* receiver,
                       std::function<void(const QModelIndex&)> navigate)
{
    // Qt's activated may coincide with clicked. Give each table one explicit
    // mouse gesture and keep Enter local to the focused table.
    const auto signal = gesture == RowActivation::SingleClick ? &QTableView::clicked : &QTableView::doubleClicked;
    QObject::connect(table, signal, receiver, navigate);
    for (const auto key : {Qt::Key_Return, Qt::Key_Enter}) {
        auto* shortcut = new QShortcut(key, table);
        shortcut->setContext(Qt::WidgetShortcut);
        QObject::connect(shortcut, &QShortcut::activated, receiver, [table, navigate] {
            const auto index = table->currentIndex();
            if (index.isValid() && index.flags().testFlag(Qt::ItemIsEnabled))
                navigate(index);
        });
    }
}

QFrame* divider(QWidget* parent, Qt::Orientation orientation)
{
    auto* line = new QFrame(parent);
    line->setFrameShape(orientation == Qt::Vertical ? QFrame::VLine : QFrame::HLine);
    line->setFrameShadow(QFrame::Plain);
    line->setStyleSheet("color: palette(mid);");
    return line;
}

Caption::Caption(QWidget* parent) : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
}

void Caption::paintEvent(QPaintEvent*)
{
    QPainter painter(this);
    painter.setPen(palette().color(foregroundRole()));
    painter.drawText(contentsRect(), static_cast<int>(alignment()) | Qt::TextSingleLine,
                     fontMetrics().elidedText(text(), Qt::ElideMiddle, contentsRect().width()));
}

} // namespace workspaceui
