#pragma once

#include "core/AppPreferences.h"
#include "core/Label.h"

#include <QColor>
#include <QFont>
#include <QGraphicsView>
#include <QHash>
#include <QImage>
#include <QRectF>
#include <QSet>
#include <QSize>
#include <QStringList>
#include <QVector>

#include <optional>

class CanvasLabelTextBubbleItem;
class QGraphicsItem;
class QGraphicsOpacityEffect;
class QGraphicsRectItem;
class QGraphicsTextItem;
class QLabel;

class ImageCanvas : public QGraphicsView {
    Q_OBJECT

public:
    enum class InteractionMode {
        Label,
        Selection,
    };

    enum class PointerInteractionState {
        Idle,
        PendingLabelCreate,
        PendingLabelSelect,
        PendingEmptyClick,
        PendingLabelMove,
        MovingLabel,
        SelectingRegion,
        MiddleButtonPanning,
    };

    explicit ImageCanvas(QWidget* parent = nullptr);
    ~ImageCanvas() override;

    void setPanAxes(Qt::Orientations axes) { m_panAxes = axes; }
    void setInteractionMode(InteractionMode mode);
    InteractionMode interactionMode() const noexcept;
    void setReadOnly(bool readOnly);
    bool isReadOnly() const noexcept;
    void setPreferences(const labelqt::core::AppPreferences& preferences);
    void setImage(const QString& path, const QVector<labelqt::core::Label>& labels);
    void setImage(const QString& path, const QImage& image, const QVector<labelqt::core::Label>& labels);
    void setImageLoading(const QString& path, const QVector<labelqt::core::Label>& labels);
    void setLabels(const QVector<labelqt::core::Label>& labels);
    void setGroups(QStringList groups);
    void setVisibleGroups(QStringList groups);
    void setSelectedLabel(int index);
    void setSelectedLabels(QVector<int> indexes);
    void setSelectedLabelTextBubblesVisible(bool visible);
    void setLabelTextPreview(int index, const QString& text);
    void clearLabelTextPreview(int index);
    void centerOnLabel(int index);
    void focusImagePosition(QPointF normalizedTarget);
    void centerOnSelectedLabel(const QUuid& id);
    QPoint globalPositionForLabel(int index) const;
    bool hasSelection() const noexcept;
    QRectF normalizedSelectionRect() const noexcept;
    bool copyImageToClipboard();
    std::optional<QPointF> normalizedCursorImagePosition() const;
    void fitImage(bool widthOnly);
    void setZoomPercent(int percent);
    int zoomPercent() const noexcept;
    QPointF normalizedViewCenter() const;
    void restoreView(int zoomPercent, QPointF normalizedCenter);

signals:
    void manualViewChangeRequested();
    void labelCreateRequested(QPointF normalizedPosition);
    void labelMoveRequested(int index, QPointF normalizedPosition);
    void labelsMoveRequested(QVector<int> indexes, QVector<QPointF> normalizedPositions);
    void labelSelected(int index);
    void labelClicked(int index, Qt::KeyboardModifiers modifiers);
    void emptyAreaClicked();
    void labelTextEditRequested(int index);
    void labelDeleteRequested(int index);
    void labelHovered(int index);
    void zoomPercentChanged(int percent);
    void viewportStateChanged(int zoomPercent, QPointF normalizedCenter);
    void selectionChanged(QRectF normalizedRect);
    void imageCopiedToClipboard();

protected:
    bool event(QEvent* event) override;
    void updateScenePadding();
    void hideHoveredLabelToolTip();
    void scrollContentsBy(int dx, int dy) override;
    void keyPressEvent(QKeyEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;
    void leaveEvent(QEvent* event) override;

private:
    void resetViewAnchors();
    void resetResizeAnchors();
    QPointF labelSceneCenter(QPointF normalizedTarget) const;
    void clearSceneItems();
    void showSceneMessage(const QString& message);
    void rebuildLabelItems();
    void placeSelectedBubbles();
    void applyAutomaticFit();
    void applyZoom();
    void setZoomPercentAt(int percent, QPointF sceneAnchor, QPointF globalAnchor);
    void scrollScenePointToViewportPosition(QPointF scenePoint, QPointF viewportPosition);
    void scheduleResizeCenterRestore(QPointF sceneCenter);
    void restorePendingResizeCenter();
    void scheduleResizeCenterAnchorClear();
    void notifyViewportStateChanged();
    bool isLabelVisible(const labelqt::core::Label& label) const;
    int labelIndexAt(QPoint viewportPosition) const;
    bool hasMoveLabelModifiers(Qt::KeyboardModifiers modifiers) const;
    int displayNumberForLabel(int index) const;
    QString displayTextForLabel(int index) const;
    void updateHoveredLabelToolTip(const QPoint& viewportPosition, const QPoint& globalPosition);
    void setHoveredLabelIndex(int index);
    labelqt::core::LabelGroupStyle styleForGroup(const QString& group) const;
    QPointF normalizedPositionFromScene(QPointF scenePosition) const;
    QRectF imageClampedSceneRect(QPointF firstScenePosition, QPointF secondScenePosition) const;
    QRectF normalizedRectFromSceneRect(QRectF sceneRect) const;
    void beginSelection(QPoint viewportPosition);
    void updateSelection(QPoint viewportPosition);
    void finishSelection(QPoint viewportPosition);
    void clearSelection();
    void updateCursorForInteractionMode();
    void resetPointerInteraction();
    void validateMarkerPress(const QVector<labelqt::core::Label>& labels);
    QPointF markerDragDelta(QPoint viewportPosition) const;
    QPoint constrainedPan(QPoint delta) const;
    QPointF displayedPosition(int index) const;

    QGraphicsScene m_scene;
    QGraphicsPixmapItem* m_pixmapItem{nullptr};
    QGraphicsRectItem* m_selectionItem{nullptr};
    QGraphicsTextItem* m_statusTextItem{nullptr};
    QLabel* m_hoverToolTip{nullptr};
    QGraphicsOpacityEffect* m_hoverOpacityEffect{nullptr};
    QVector<labelqt::core::Label> m_labels;
    QVector<QGraphicsItem*> m_labelItems;
    QVector<CanvasLabelTextBubbleItem*> m_bubbles;
    QString m_imagePath;
    QSet<int> m_selectedLabels;
    bool m_selectedLabelTextBubblesVisible{true};
    int m_zoomPercent{100};
    double m_markerDiameterPixels{20.0};
    double m_markerFontPointSize{10.0};
    double m_textBubbleOpacity{1.0};
    int m_textBubbleMaxLineCharacters{labelqt::core::defaultMarkerTextBubbleMaxLineCharacters};
    QFont m_textBubbleFont;
    QHash<int, QString> m_labelTextPreviews;
    Qt::KeyboardModifiers m_moveLabelModifiers{Qt::ControlModifier};
    QStringList m_groups;
    QSet<QString> m_visibleGroups;
    QVector<labelqt::core::LabelGroupStyle> m_groupStyles;
    bool m_hasUserZoom{false};
    bool m_isDestroying{false};
    bool m_readOnly{false};
    PointerInteractionState m_pointerState{PointerInteractionState::Idle};
    int m_pendingLabelSelectIndex{-1};
    int m_hoveredLabelIndex{-1};
    Qt::KeyboardModifiers m_pendingLabelSelectModifiers{Qt::NoModifier};
    QVector<int> m_movingLabelIndexes;
    QPointF m_dragDelta;
    std::optional<QPointF> m_wheelZoomSceneAnchor;
    QPointF m_wheelZoomGlobalAnchor;
    struct LabelFocus {
        QPointF normalizedTarget;
        QSize canvasSize;
    };
    std::optional<LabelFocus> m_labelFocus;
    std::optional<QPointF> m_resizeSceneCenterAnchor;
    std::optional<QPointF> m_pendingResizeSceneCenter;
    QSize m_lastViewportSize;
    quint64 m_resizeAnchorClearGeneration{0};
    bool m_resizeCenterRestoreScheduled{false};
    QPoint m_labelCreatePressPosition;
    QPoint m_labelSelectPressPosition;
    QPoint m_emptyClickPressPosition;
    Qt::Orientations m_panAxes{Qt::Horizontal | Qt::Vertical};
    QPoint m_handPanOrigin;
    QPoint m_lastMiddlePanPosition;
    QPointF m_selectionStartScenePosition;
    QRectF m_normalizedSelectionRect;
    InteractionMode m_interactionMode{InteractionMode::Label};
};
