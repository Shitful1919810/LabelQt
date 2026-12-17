#pragma once

#include <QTableView>

namespace labelqt::core {
class AppPreferences;
}
namespace labelqt::services {
class SessionStateStore;
}

class QDragMoveEvent;
class QDropEvent;
class QDragLeaveEvent;
class QFocusEvent;
class QPaintEvent;

class LabelTableView final : public QTableView {
    Q_OBJECT

public:
    explicit LabelTableView(QWidget* parent = nullptr);

    void configureColumns(const labelqt::services::SessionStateStore& store);
    void saveColumnWidths(const labelqt::services::SessionStateStore& store) const;
    void applyPreferences(const labelqt::core::AppPreferences& preferences);
    void applyEditorHeight(const QPersistentModelIndex& index, int height);

protected:
    int sizeHintForRow(int row) const override;
    void initViewItemOption(QStyleOptionViewItem* option) const override;
    void dragMoveEvent(QDragMoveEvent* event) override;
    void dragLeaveEvent(QDragLeaveEvent* event) override;
    void dropEvent(QDropEvent* event) override;
    void focusInEvent(QFocusEvent* event) override;
    void focusOutEvent(QFocusEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void startDrag(Qt::DropActions supportedActions) override;

private:
    int insertionRowForPosition(QPoint position) const;
    int insertionLineY(int row) const;
    QPixmap selectedRowsDragPixmap(QPoint* hotSpot) const;
    void refreshSelectionAppearance();
    void setDropIndicatorRow(int row);
    void clearDropIndicator();

    const QFont m_defaultFont;
    QTimer* m_resizeRows;
    int m_dropIndicatorRow{-1};
};
