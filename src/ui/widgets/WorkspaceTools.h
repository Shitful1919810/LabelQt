#pragma once
#include <QIcon>
#include <QLabel>
#include <QPainterPath>
#include <functional>

class QToolButton;
class QTableView;
class QModelIndex;

namespace labelqt::core {
struct LabelGroupStyle;
enum class MarkerShape;
}

namespace workspaceui {

QPainterPath markerPath(const QRectF& rect, labelqt::core::MarkerShape shape);
QIcon markerIcon(labelqt::core::MarkerShape shape, const QColor& color);
void drawGroupMarker(QPainter& painter, const QRectF& rect, const labelqt::core::LabelGroupStyle& style);

QIcon icon(const QString& name, const QPalette& palette);
QToolButton* tool(QWidget* parent, const QString& name, const QString& text, bool caption = false);

void styleTable(QTableView* table);

enum class RowActivation { SingleClick, DoubleClick };
void bindRowNavigation(QTableView* table, RowActivation gesture, QObject* receiver,
                       std::function<void(const QModelIndex&)> navigate);

QFrame* divider(QWidget* parent, Qt::Orientation orientation = Qt::Vertical);

class Caption final : public QLabel {
public:
    explicit Caption(QWidget* parent);

protected:
    void paintEvent(QPaintEvent*) override;
};

} // namespace workspaceui
