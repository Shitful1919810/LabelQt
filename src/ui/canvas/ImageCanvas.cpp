#include "ui/canvas/ImageCanvas.h"

#include "core/ImageViewport.h"
#include "ui/canvas/CanvasLabelItems.h"
#include "services/label/LabelVisibility.h"

#include <QApplication>
#include <QClipboard>
#include <QCursor>
#include <QGraphicsOpacityEffect>
#include <QGraphicsPixmapItem>
#include <QGraphicsRectItem>
#include <QGraphicsTextItem>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPalette>
#include <QPen>
#include <QPixmap>
#include <QScrollBar>
#include "ui/widgets/ThemeManager.h"
#include <QScreen>
#include <QSignalBlocker>
#include <QTimer>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <utility>

namespace {
constexpr int resizeCenterAnchorClearDelayMs = 180;

QPointF clampedNormalizedPosition(QPointF position)
{
    return {std::clamp(position.x(), 0.0, 1.0), std::clamp(position.y(), 0.0, 1.0)};
}

QPoint clampedToolTipGlobalPosition(QPoint preferredPosition, QSize toolTipSize, QPoint anchorPosition)
{
    const QScreen* screen = QGuiApplication::screenAt(anchorPosition);
    if (screen == nullptr) {
        screen = QGuiApplication::primaryScreen();
    }
    if (screen == nullptr) {
        return preferredPosition;
    }

    constexpr int screenMargin = 4;
    const QRect available = screen->availableGeometry().adjusted(screenMargin, screenMargin, -screenMargin, -screenMargin);
    QPoint position = preferredPosition;
    if (position.x() + toolTipSize.width() > available.right()) {
        position.setX(available.right() - toolTipSize.width() + 1);
    }
    if (position.y() + toolTipSize.height() > available.bottom()) {
        position.setY(available.bottom() - toolTipSize.height() + 1);
    }
    position.setX(std::max(available.left(), position.x()));
    position.setY(std::max(available.top(), position.y()));
    return position;
}

} // namespace

ImageCanvas::ImageCanvas(QWidget* parent) : QGraphicsView(parent)
{
    m_textBubbleFont = QApplication::font();

    setScene(&m_scene);
    setFrameShape(QFrame::NoFrame);
    setBackgroundBrush(palette().midlight());
    setDragMode(QGraphicsView::ScrollHandDrag);
    setRenderHints(QPainter::Antialiasing | QPainter::SmoothPixmapTransform);
    setTransformationAnchor(QGraphicsView::NoAnchor);
    setResizeAnchor(QGraphicsView::NoAnchor);
    setFocusPolicy(Qt::StrongFocus);
    setMouseTracking(true);
    viewport()->setMouseTracking(true);
    m_lastViewportSize = viewport()->size();
    updateCursorForInteractionMode();
    connect(this, &ImageCanvas::manualViewChangeRequested, this, &ImageCanvas::resetResizeAnchors);
    connect(horizontalScrollBar(), &QScrollBar::valueChanged, this, &ImageCanvas::notifyViewportStateChanged);
    connect(verticalScrollBar(), &QScrollBar::valueChanged, this, &ImageCanvas::notifyViewportStateChanged);
    for (auto* bar : {horizontalScrollBar(), verticalScrollBar()})
        connect(bar, &QScrollBar::actionTriggered, this, &ImageCanvas::manualViewChangeRequested);

    // Keep the bubble as a top-level, mouse-transparent tooltip so it can cross the
    // canvas edge without stealing events from the label table or scroll bars.
    m_hoverToolTip = new QLabel(this, Qt::ToolTip | Qt::FramelessWindowHint | Qt::WindowDoesNotAcceptFocus);
    m_hoverToolTip->setAttribute(Qt::WA_TransparentForMouseEvents);
    m_hoverToolTip->setAttribute(Qt::WA_ShowWithoutActivating);
    m_hoverToolTip->setTextFormat(Qt::RichText);
    m_hoverToolTip->setMargin(6);
    m_hoverToolTip->setStyleSheet(QStringLiteral("QLabel {"
                                                 "background-color: rgba(31, 41, 55, 245);"
                                                 "color: white;"
                                                 "border: 1px solid rgba(17, 24, 39, 230);"
                                                 "border-radius: 3px;"
                                                 "}"));
    m_hoverOpacityEffect = new QGraphicsOpacityEffect(m_hoverToolTip);
    m_hoverOpacityEffect->setOpacity(1.0);
    m_hoverToolTip->setGraphicsEffect(m_hoverOpacityEffect);
    m_hoverToolTip->hide();
}

ImageCanvas::~ImageCanvas()
{
    m_isDestroying = true;
    disconnect(horizontalScrollBar(), nullptr, this, nullptr);
    disconnect(verticalScrollBar(), nullptr, this, nullptr);
    hideHoveredLabelToolTip();
    clearSceneItems();
    setScene(nullptr);
}

void ImageCanvas::setInteractionMode(InteractionMode mode)
{
    if (m_interactionMode == mode) {
        return;
    }

    m_interactionMode = mode;
    resetPointerInteraction();
    hideHoveredLabelToolTip();
    setDragMode(m_interactionMode == InteractionMode::Label ? QGraphicsView::ScrollHandDrag : QGraphicsView::NoDrag);
    updateCursorForInteractionMode();
    if (m_interactionMode == InteractionMode::Label) {
        clearSelection();
        emit selectionChanged({});
    }
    rebuildLabelItems();
}

ImageCanvas::InteractionMode ImageCanvas::interactionMode() const noexcept
{
    return m_interactionMode;
}

void ImageCanvas::setReadOnly(bool readOnly)
{
    if (m_readOnly == readOnly) {
        return;
    }

    m_readOnly = readOnly;
    resetPointerInteraction();
    rebuildLabelItems();
}

bool ImageCanvas::isReadOnly() const noexcept
{
    return m_readOnly;
}

void ImageCanvas::setPreferences(const labelqt::core::AppPreferences& preferences)
{
    m_markerDiameterPixels = preferences.labelMarkerDiameterPixels();
    m_markerFontPointSize = preferences.labelMarkerFontPointSize();
    m_textBubbleOpacity = preferences.markerTextBubbleOpacity();
    m_textBubbleMaxLineCharacters = preferences.markerTextBubbleMaxLineCharacters();
    if (m_hoverOpacityEffect != nullptr) {
        m_hoverOpacityEffect->setOpacity(std::clamp(m_textBubbleOpacity, 0.0, 1.0));
    }
    m_textBubbleFont = QApplication::font();
    if (!preferences.markerTextBubbleFontFamily().isEmpty()) {
        m_textBubbleFont.setFamily(preferences.markerTextBubbleFontFamily());
    }
    if (preferences.markerTextBubbleFontPointSize() > 0.0) {
        m_textBubbleFont.setPointSizeF(preferences.markerTextBubbleFontPointSize());
    }
    m_textBubbleFont = labelqt::ui::withSymbolFont(m_textBubbleFont);
    m_moveLabelModifiers = preferences.moveLabelModifiers();
    m_groupStyles = preferences.groupStyles();
    rebuildLabelItems();
}

void ImageCanvas::setImage(const QString& path, const QVector<labelqt::core::Label>& labels)
{
    if (path.isEmpty()) {
        setImage(path, QImage(), labels);
        return;
    }
    setImage(path, QImage(path), labels);
}

void ImageCanvas::setImage(const QString& path, const QImage& image, const QVector<labelqt::core::Label>& labels)
{
    hideHoveredLabelToolTip();
    m_imagePath = path;
    m_labels = labels;
    for (auto it = m_selectedLabels.begin(); it != m_selectedLabels.end();) {
        if (*it < 0 || *it >= m_labels.size()) {
            it = m_selectedLabels.erase(it);
        }
        else {
            ++it;
        }
    }
    m_labelTextPreviews.clear();
    m_normalizedSelectionRect = {};
    resetPointerInteraction();

    clearSceneItems();
    if (path.isEmpty()) {
        m_hasUserZoom = false;
        if (m_zoomPercent != 100) {
            m_zoomPercent = 100;
            emit zoomPercentChanged(m_zoomPercent);
        }
        m_scene.setSceneRect(QRectF(QPointF(0.0, 0.0), QSizeF(1.0, 1.0)));
        resetTransform();
        return;
    }
    if (image.isNull()) {
        showSceneMessage(tr("Failed to load image"));
        return;
    }

    m_pixmapItem = m_scene.addPixmap(QPixmap::fromImage(image));
    m_pixmapItem->setTransformationMode(Qt::SmoothTransformation);
    m_scene.setSceneRect(m_pixmapItem->boundingRect());
    rebuildLabelItems();

    if (!m_hasUserZoom) {
        applyAutomaticFit();
        updateScenePadding();
    }
    else {
        applyZoom();
    }
}

void ImageCanvas::setImageLoading(const QString& path, const QVector<labelqt::core::Label>& labels)
{
    hideHoveredLabelToolTip();
    m_imagePath = path;
    m_labels = labels;
    m_selectedLabels.clear();
    m_labelTextPreviews.clear();
    m_normalizedSelectionRect = {};
    resetPointerInteraction();

    clearSceneItems();
    showSceneMessage(tr("Loading image..."));
}

void ImageCanvas::resetViewAnchors()
{
    m_wheelZoomSceneAnchor.reset();
    resetResizeAnchors();
}

void ImageCanvas::resetResizeAnchors()
{
    m_labelFocus.reset();
    m_resizeSceneCenterAnchor.reset();
    m_pendingResizeSceneCenter.reset();
}

void ImageCanvas::clearSceneItems()
{
    resetViewAnchors();
    m_pixmapItem = nullptr;
    m_selectionItem = nullptr;
    m_statusTextItem = nullptr;
    m_bubbles.clear();
    m_labelItems.clear();
    m_scene.clear();
}

void ImageCanvas::showSceneMessage(const QString& message)
{
    m_statusTextItem = m_scene.addText(message);
    m_statusTextItem->setDefaultTextColor(palette().color(QPalette::WindowText));
    m_statusTextItem->setFlag(QGraphicsItem::ItemIgnoresTransformations);
    m_statusTextItem->setZValue(20.0);
    m_statusTextItem->setPos(0.0, 0.0);
    m_scene.setSceneRect(QRectF(QPointF(0.0, 0.0), QSizeF(1.0, 1.0)));
    resetTransform();
}

void ImageCanvas::validateMarkerPress(const QVector<labelqt::core::Label>& labels)
{
    // A drag is atomic. Never reinterpret a captured index after a reorder, undo or filter change.
    const auto valid = [&](int i) {
        return i >= 0 && i < labels.size() && i < m_labels.size() && isLabelVisible(labels.at(i)) &&
               labels.at(i).id() == m_labels.at(i).id() && labels.at(i).position() == m_labels.at(i).position();
    };
    if ((m_pendingLabelSelectIndex >= 0 && !valid(m_pendingLabelSelectIndex)) ||
        !std::ranges::all_of(m_movingLabelIndexes, valid))
        resetPointerInteraction();
}

void ImageCanvas::setLabels(const QVector<labelqt::core::Label>& labels)
{
    hideHoveredLabelToolTip();
    validateMarkerPress(labels);
    m_labels = labels;
    for (auto it = m_selectedLabels.begin(); it != m_selectedLabels.end();) {
        if (*it < 0 || *it >= m_labels.size()) {
            it = m_selectedLabels.erase(it);
        }
        else {
            ++it;
        }
    }
    for (auto it = m_labelTextPreviews.begin(); it != m_labelTextPreviews.end();) {
        if (it.key() < 0 || it.key() >= m_labels.size()) {
            it = m_labelTextPreviews.erase(it);
        }
        else {
            ++it;
        }
    }
    rebuildLabelItems();
}

void ImageCanvas::setGroups(QStringList groups)
{
    m_groups = std::move(groups);
    rebuildLabelItems();
}

void ImageCanvas::setVisibleGroups(QStringList groups)
{
    m_visibleGroups = QSet<QString>(groups.cbegin(), groups.cend());
    validateMarkerPress(m_labels);
    hideHoveredLabelToolTip();
    rebuildLabelItems();
}

void ImageCanvas::setSelectedLabel(int index)
{
    setSelectedLabels(index >= 0 ? QVector<int>{index} : QVector<int>{});
}

void ImageCanvas::setSelectedLabels(QVector<int> indexes)
{
    QSet<int> selectedLabels;
    for (int index : indexes) {
        if (index >= 0 && index < m_labels.size() && isLabelVisible(m_labels.at(index))) {
            selectedLabels.insert(index);
        }
    }

    if (m_selectedLabels == selectedLabels) {
        return;
    }

    m_selectedLabels = std::move(selectedLabels);
    rebuildLabelItems();
}

void ImageCanvas::setSelectedLabelTextBubblesVisible(bool visible)
{
    if (m_selectedLabelTextBubblesVisible == visible) {
        return;
    }

    m_selectedLabelTextBubblesVisible = visible;
    if (!visible) {
        hideHoveredLabelToolTip();
    }
    rebuildLabelItems();
}

void ImageCanvas::setLabelTextPreview(int index, const QString& text)
{
    if (index < 0 || index >= m_labels.size()) {
        return;
    }

    if (m_labelTextPreviews.value(index) == text) {
        return;
    }

    m_labelTextPreviews.insert(index, text);
    rebuildLabelItems();
}

void ImageCanvas::clearLabelTextPreview(int index)
{
    if (!m_labelTextPreviews.remove(index)) {
        return;
    }

    rebuildLabelItems();
}

void ImageCanvas::centerOnLabel(int index)
{
    if (m_pixmapItem == nullptr || index < 0 || index >= m_labels.size()) {
        return;
    }

    focusImagePosition(displayedPosition(index));
}

void ImageCanvas::focusImagePosition(QPointF normalizedTarget)
{
    if (!m_pixmapItem)
        return;
    resetViewAnchors();
    m_labelFocus = LabelFocus{normalizedTarget, size()};
    centerOn(labelSceneCenter(m_labelFocus->normalizedTarget));
}

QPointF ImageCanvas::labelSceneCenter(QPointF normalizedTarget) const
{
    const QRectF rect = m_pixmapItem->boundingRect();
    const QPointF position = labelqt::core::boundedImageCenter(
        normalizedTarget, transform().mapRect(rect).size(), viewport()->size());
    return {rect.left() + position.x() * rect.width(), rect.top() + position.y() * rect.height()};
}

void ImageCanvas::centerOnSelectedLabel(const QUuid& id)
{
    for (const int index : m_selectedLabels) {
        if (index < 0 || index >= m_labels.size())
            continue;
        const auto& label = m_labels.at(index);
        if (label.id() == id && isLabelVisible(label)) {
            centerOnLabel(index);
            return;
        }
    }
}

QPoint ImageCanvas::globalPositionForLabel(int index) const
{
    if (m_pixmapItem == nullptr || index < 0 || index >= m_labels.size()) {
        return viewport()->mapToGlobal(viewport()->rect().center());
    }

    const QRectF rect = m_pixmapItem->boundingRect();
    const QPointF position = displayedPosition(index);
    const QPoint viewportPosition =
        mapFromScene(rect.left() + position.x() * rect.width(), rect.top() + position.y() * rect.height());
    return viewport()->mapToGlobal(viewportPosition);
}

bool ImageCanvas::hasSelection() const noexcept
{
    return m_normalizedSelectionRect.width() > 0.0 && m_normalizedSelectionRect.height() > 0.0;
}

QRectF ImageCanvas::normalizedSelectionRect() const noexcept
{
    return m_normalizedSelectionRect;
}

std::optional<QPointF> ImageCanvas::normalizedCursorImagePosition() const
{
    if (m_pixmapItem == nullptr) {
        return std::nullopt;
    }

    const QPoint viewportPosition = viewport()->mapFromGlobal(QCursor::pos());
    if (!viewport()->rect().contains(viewportPosition)) {
        return std::nullopt;
    }

    const QPointF scenePosition = mapToScene(viewportPosition);
    if (!m_pixmapItem->contains(scenePosition)) {
        return std::nullopt;
    }

    return normalizedPositionFromScene(scenePosition);
}

void ImageCanvas::fitImage(bool widthOnly)
{
    emit manualViewChangeRequested();
    if (!m_pixmapItem)
        return;
    const auto size = m_pixmapItem->boundingRect().size();
    const auto available = viewport()->size() - QSize(4, 4);
    if (size.isEmpty() || available.isEmpty())
        return;
    const double scale = available.width() / size.width();
    const double fit = widthOnly ? scale : std::min(scale, available.height() / size.height());
    restoreView(qFloor(fit * 100), {0.5, 0.5});
    emit zoomPercentChanged(m_zoomPercent);
}

void ImageCanvas::setZoomPercent(int percent)
{
    emit manualViewChangeRequested();
    percent = std::clamp(percent, 10, 400);
    if (m_hasUserZoom && m_zoomPercent == percent) {
        return;
    }

    m_hasUserZoom = true;
    m_wheelZoomSceneAnchor.reset();
    m_zoomPercent = percent;
    applyZoom();
    notifyViewportStateChanged();
}

int ImageCanvas::zoomPercent() const noexcept
{
    return m_zoomPercent;
}

QPointF ImageCanvas::normalizedViewCenter() const
{
    if (m_pixmapItem == nullptr) {
        return QPointF(0.5, 0.5);
    }

    return normalizedPositionFromScene(mapToScene(viewport()->rect().center()));
}

void ImageCanvas::restoreView(int zoomPercent, QPointF normalizedCenter)
{
    if (m_pixmapItem == nullptr) {
        return;
    }

    m_hasUserZoom = true;
    resetViewAnchors();
    m_zoomPercent = std::clamp(zoomPercent, 10, 400);
    applyZoom();

    normalizedCenter.setX(std::clamp(normalizedCenter.x(), 0.0, 1.0));
    normalizedCenter.setY(std::clamp(normalizedCenter.y(), 0.0, 1.0));
    const QRectF rect = m_pixmapItem->boundingRect();
    centerOn(rect.left() + normalizedCenter.x() * rect.width(), rect.top() + normalizedCenter.y() * rect.height());
    notifyViewportStateChanged();
}

void ImageCanvas::keyPressEvent(QKeyEvent* event)
{
    if (m_interactionMode == InteractionMode::Selection && event->matches(QKeySequence::Copy)) {
        if (copyImageToClipboard()) {
            emit imageCopiedToClipboard();
        }
        event->accept();
        return;
    }
    QGraphicsView::keyPressEvent(event);
}

bool ImageCanvas::event(QEvent* event)
{
    if (event->type() == QEvent::WindowDeactivate || event->type() == QEvent::Hide) {
        const bool moving = m_pointerState == PointerInteractionState::MovingLabel;
        const bool panning = m_pointerState == PointerInteractionState::MiddleButtonPanning;
        if (m_pointerState == PointerInteractionState::SelectingRegion)
            clearSelection();
        resetPointerInteraction();
        if (moving)
            rebuildLabelItems();
        if (panning)
            updateCursorForInteractionMode();
    }
    return QGraphicsView::event(event);
}

void ImageCanvas::mousePressEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton)
        emit manualViewChangeRequested();
    // A second mouse button must not take over a drag or delete its target.
    if (m_pointerState != PointerInteractionState::Idle && (event->buttons() & ~event->button())) {
        event->accept();
        return;
    }
    if (event->button() == Qt::MiddleButton) {
        setFocus();
        resetPointerInteraction();
        m_pointerState = PointerInteractionState::MiddleButtonPanning;
        m_lastMiddlePanPosition = event->pos();
        hideHoveredLabelToolTip();
        viewport()->setCursor(Qt::ClosedHandCursor);
        event->accept();
        return;
    }

    if (m_interactionMode == InteractionMode::Selection && event->button() == Qt::LeftButton) {
        setFocus();
        beginSelection(event->pos());
        event->accept();
        return;
    }

    if (m_interactionMode == InteractionMode::Label && event->button() == Qt::RightButton && !m_readOnly) {
        const int labelIndex = labelIndexAt(event->pos());
        if (labelIndex >= 0 && labelIndex < m_labels.size() && isLabelVisible(m_labels.at(labelIndex))) {
            setFocus();
            resetPointerInteraction();
            hideHoveredLabelToolTip();
            emit labelDeleteRequested(labelIndex);
            event->accept();
            return;
        }
    }

    if (event->button() == Qt::LeftButton) {
        setFocus();
        resetPointerInteraction();

        const int labelIndex = labelIndexAt(event->pos());
        const bool pressedMarker =
            labelIndex >= 0 && labelIndex < m_labels.size() && isLabelVisible(m_labels.at(labelIndex));
        if (pressedMarker) {
            m_pendingLabelSelectIndex = labelIndex;
            m_pendingLabelSelectModifiers = event->modifiers();
            m_labelSelectPressPosition = event->pos();
            if (!m_readOnly && hasMoveLabelModifiers(event->modifiers())) {
                m_pointerState = PointerInteractionState::PendingLabelMove;
                if (m_selectedLabels.contains(labelIndex)) {
                    m_movingLabelIndexes = m_selectedLabels.values();
                    std::ranges::sort(m_movingLabelIndexes);
                    validateMarkerPress(m_labels);
                }
                else {
                    m_movingLabelIndexes = {labelIndex};
                }
                event->accept();
                return;
            }
            else {
                m_pointerState = PointerInteractionState::PendingLabelSelect;
            }
        }

        if (!pressedMarker) {
            m_pointerState = PointerInteractionState::PendingEmptyClick;
            m_emptyClickPressPosition = event->pos();
            if (!m_readOnly && m_pixmapItem != nullptr && m_pixmapItem->contains(mapToScene(event->pos()))) {
                m_pointerState = PointerInteractionState::PendingLabelCreate;
                m_labelCreatePressPosition = event->pos();
            }
        }
    }

    if (event->button() == Qt::LeftButton)
        m_handPanOrigin = event->pos();
    QGraphicsView::mousePressEvent(event);
}

void ImageCanvas::mouseDoubleClickEvent(QMouseEvent* event)
{
    if (m_interactionMode == InteractionMode::Selection && event->button() == Qt::LeftButton) {
        event->accept();
        return;
    }

    if (event->button() == Qt::LeftButton && !m_readOnly) {
        setFocus();
        resetPointerInteraction();

        const int labelIndex = labelIndexAt(event->pos());
        if (labelIndex >= 0 && labelIndex < m_labels.size() && isLabelVisible(m_labels.at(labelIndex))) {
            emit labelSelected(labelIndex);
            emit labelTextEditRequested(labelIndex);
            hideHoveredLabelToolTip();
            event->accept();
            return;
        }
    }

    QGraphicsView::mouseDoubleClickEvent(event);
}

QPoint ImageCanvas::constrainedPan(QPoint delta) const
{
    return {m_panAxes.testFlag(Qt::Horizontal) ? delta.x() : 0,
            m_panAxes.testFlag(Qt::Vertical) ? delta.y() : 0};
}

void ImageCanvas::mouseMoveEvent(QMouseEvent* event)
{
    if (m_pointerState == PointerInteractionState::MiddleButtonPanning) {
        if (!(event->buttons() & Qt::MiddleButton)) {
            resetPointerInteraction();
            updateCursorForInteractionMode();
            return;
        }
        const QPoint delta = constrainedPan(event->pos() - m_lastMiddlePanPosition);
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - delta.x());
        verticalScrollBar()->setValue(verticalScrollBar()->value() - delta.y());
        m_lastMiddlePanPosition = event->pos();
        hideHoveredLabelToolTip();
        notifyViewportStateChanged();
        event->accept();
        return;
    }

    if (m_interactionMode == InteractionMode::Selection && m_pointerState == PointerInteractionState::SelectingRegion) {
        updateSelection(event->pos());
        event->accept();
        return;
    }

    if (m_pointerState == PointerInteractionState::PendingLabelMove ||
        m_pointerState == PointerInteractionState::MovingLabel) {
        hideHoveredLabelToolTip();
        if (!(event->buttons() & Qt::LeftButton)) {
            resetPointerInteraction();
            rebuildLabelItems();
            return;
        }
        if (m_pointerState == PointerInteractionState::PendingLabelMove &&
            (event->pos() - m_labelSelectPressPosition).manhattanLength() >= QApplication::startDragDistance()) {
            m_pointerState = PointerInteractionState::MovingLabel;
            if (!m_selectedLabels.contains(m_pendingLabelSelectIndex))
                emit labelSelected(m_pendingLabelSelectIndex);
        }
        // Selection can synchronously refresh the page and invalidate the captured labels.
        if (m_pointerState == PointerInteractionState::MovingLabel) {
            m_dragDelta = markerDragDelta(event->pos());
            rebuildLabelItems();
        }
        event->accept();
        return;
    }

    if (m_pointerState == PointerInteractionState::PendingLabelCreate &&
        (event->pos() - m_labelCreatePressPosition).manhattanLength() >= QApplication::startDragDistance()) {
        m_pointerState = PointerInteractionState::Idle;
    }
    if (m_pointerState == PointerInteractionState::PendingEmptyClick &&
        (event->pos() - m_emptyClickPressPosition).manhattanLength() >= QApplication::startDragDistance()) {
        m_pointerState = PointerInteractionState::Idle;
    }
    if (m_pointerState == PointerInteractionState::PendingLabelSelect &&
        (event->pos() - m_labelSelectPressPosition).manhattanLength() >= QApplication::startDragDistance()) {
        m_pointerState = PointerInteractionState::Idle;
        m_pendingLabelSelectIndex = -1;
        m_pendingLabelSelectModifiers = Qt::NoModifier;
    }

    // Only constrain Qt's hand drag. Hit testing and click thresholds use the real pointer.
    if (dragMode() == ScrollHandDrag && event->buttons().testFlag(Qt::LeftButton) &&
        m_panAxes != (Qt::Horizontal | Qt::Vertical)) {
        const auto pos = m_handPanOrigin + constrainedPan(event->pos() - m_handPanOrigin);
        QMouseEvent pan(event->type(), pos, event->globalPosition(), event->button(), event->buttons(),
                        event->modifiers(), event->pointingDevice());
        QGraphicsView::mouseMoveEvent(&pan);
        event->setAccepted(pan.isAccepted());
    }
    else {
        QGraphicsView::mouseMoveEvent(event);
    }
    if (m_interactionMode == InteractionMode::Label && event->buttons() == Qt::NoButton) {
        updateHoveredLabelToolTip(event->pos(), event->globalPosition().toPoint());
    }
    else {
        hideHoveredLabelToolTip();
    }
}

void ImageCanvas::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::MiddleButton && m_pointerState == PointerInteractionState::MiddleButtonPanning) {
        m_pointerState = PointerInteractionState::Idle;
        updateCursorForInteractionMode();
        notifyViewportStateChanged();
        event->accept();
        return;
    }

    if (event->button() != Qt::LeftButton || m_pointerState == PointerInteractionState::MiddleButtonPanning) {
        QGraphicsView::mouseReleaseEvent(event);
        return;
    }

    if (m_pointerState == PointerInteractionState::SelectingRegion) {
        finishSelection(event->pos());
        event->accept();
        return;
    }

    if (m_pointerState == PointerInteractionState::MovingLabel) {
        const auto indexes = m_movingLabelIndexes;
        const auto delta = markerDragDelta(event->pos());
        QVector<QPointF> positions;
        positions.reserve(indexes.size());
        for (const int index : indexes)
            positions.append(clampedNormalizedPosition(m_labels.at(index).position() + delta));

        resetPointerInteraction();
        rebuildLabelItems();
        event->accept();
        if (indexes.size() == 1)
            emit labelMoveRequested(indexes.first(), positions.first());
        else
            emit labelsMoveRequested(indexes, positions);
        return;
    }

    const bool shouldCreateLabel =
        !m_readOnly && m_pointerState == PointerInteractionState::PendingLabelCreate &&
        (event->pos() - m_labelCreatePressPosition).manhattanLength() < QApplication::startDragDistance() &&
        m_pixmapItem != nullptr && m_pixmapItem->contains(mapToScene(event->pos()));
    const bool shouldClearLabelSelection =
        m_pointerState == PointerInteractionState::PendingEmptyClick &&
        (event->pos() - m_emptyClickPressPosition).manhattanLength() < QApplication::startDragDistance() &&
        m_selectedLabels.size() >= 2;
    const bool shouldSelectLabel =
        (m_pointerState == PointerInteractionState::PendingLabelSelect ||
         m_pointerState == PointerInteractionState::PendingLabelMove) &&
        (event->pos() - m_labelSelectPressPosition).manhattanLength() < QApplication::startDragDistance() &&
        m_pendingLabelSelectIndex >= 0 && m_pendingLabelSelectIndex < m_labels.size();
    const bool shouldForwardReleaseToView = m_pointerState != PointerInteractionState::PendingLabelMove;

    const auto index = m_pendingLabelSelectIndex;
    const auto modifiers = m_pendingLabelSelectModifiers;
    resetPointerInteraction();
    if (shouldForwardReleaseToView)
        QGraphicsView::mouseReleaseEvent(event);
    else
        event->accept();

    if (shouldClearLabelSelection) {
        emit emptyAreaClicked();
    }
    else if (shouldCreateLabel) {
        emit labelCreateRequested(normalizedPositionFromScene(mapToScene(event->pos())));
    }
    else if (shouldSelectLabel) {
        emit labelClicked(index, modifiers);
    }
}

void ImageCanvas::wheelEvent(QWheelEvent* event)
{
    emit manualViewChangeRequested();
    const int step = event->angleDelta().y() > 0 ? 10 : -10;
    const QPointF globalAnchor = event->globalPosition();
    if (!m_wheelZoomSceneAnchor.has_value() ||
        (globalAnchor - m_wheelZoomGlobalAnchor).manhattanLength() > 1.0) {
        m_wheelZoomSceneAnchor = mapToScene(event->position().toPoint());
        m_wheelZoomGlobalAnchor = globalAnchor;
    }
    setZoomPercentAt(m_zoomPercent + step, *m_wheelZoomSceneAnchor, globalAnchor);
    emit zoomPercentChanged(m_zoomPercent);
    event->accept();
}

void ImageCanvas::resizeEvent(QResizeEvent* event)
{
    // Scroll bars can shrink the viewport after navigation. Only an outer resize
    // (e.g. dragging the splitter) switches back to preserving the scene center.
    if (m_labelFocus && m_labelFocus->canvasSize != size())
        m_labelFocus.reset();
    const QSize previousViewportSize = m_lastViewportSize.isValid() ? m_lastViewportSize : viewport()->size();
    const QPoint previousViewportCenter((previousViewportSize.width() - 1) / 2,
                                        (previousViewportSize.height() - 1) / 2);
    std::optional<QPointF> sceneCenterBeforeResize;
    if (m_hasUserZoom && m_pixmapItem != nullptr && !m_labelFocus) {
        if (!m_resizeSceneCenterAnchor.has_value()) {
            m_resizeSceneCenterAnchor = mapToScene(previousViewportCenter);
        }
        sceneCenterBeforeResize = m_resizeSceneCenterAnchor;
    }
    const QSignalBlocker horizontalBlocker(horizontalScrollBar());
    const QSignalBlocker verticalBlocker(verticalScrollBar());

    QGraphicsView::resizeEvent(event);
    if (!m_hasUserZoom && m_pixmapItem != nullptr) {
        applyAutomaticFit();
    }
    updateScenePadding();

    if (m_labelFocus && m_pixmapItem) {
        scheduleResizeCenterRestore(labelSceneCenter(m_labelFocus->normalizedTarget));
    }
    else if (sceneCenterBeforeResize.has_value() && m_pixmapItem != nullptr) {
        scheduleResizeCenterRestore(*sceneCenterBeforeResize);
        scheduleResizeCenterAnchorClear();
    }
    m_lastViewportSize = viewport()->size();
    if (!m_pendingResizeSceneCenter) {
        notifyViewportStateChanged();
    }
}

void ImageCanvas::leaveEvent(QEvent* event)
{
    if (m_pointerState == PointerInteractionState::MiddleButtonPanning) {
        m_pointerState = PointerInteractionState::Idle;
        updateCursorForInteractionMode();
    }
    hideHoveredLabelToolTip();
    QGraphicsView::leaveEvent(event);
}

void ImageCanvas::rebuildLabelItems()
{
    m_bubbles.clear();
    for (QGraphicsItem* item : m_labelItems) {
        m_scene.removeItem(item);
        delete item;
    }
    m_labelItems.clear();

    if (m_pixmapItem == nullptr) {
        return;
    }

    const QRectF rect = m_pixmapItem->boundingRect();
    const auto visible = labelqt::services::LabelVisibility::sourceIndexes(m_labels, m_visibleGroups);
    for (int row = 0; row < visible.size(); ++row) {
        const int i = visible.at(row);
        const int displayNumber = row + 1;
        const labelqt::core::LabelGroupStyle style = styleForGroup(m_labels.at(i).group());
        auto* marker = new CanvasLabelMarkerItem(i, displayNumber, m_selectedLabels.contains(i), style);
        const QPointF position = displayedPosition(i);
        marker->setPos(rect.left() + position.x() * rect.width(), rect.top() + position.y() * rect.height());
        m_scene.addItem(marker);
        m_labelItems.append(marker);

        if (m_selectedLabelTextBubblesVisible && m_interactionMode == InteractionMode::Label &&
            m_selectedLabels.contains(i)) {
            auto* bubble = new CanvasLabelTextBubbleItem(displayNumber, displayTextForLabel(i), style, m_textBubbleFont,
                                                         m_textBubbleOpacity, m_textBubbleMaxLineCharacters);
            bubble->setPos(marker->pos());
            m_scene.addItem(bubble);
            m_labelItems.append(bubble);
            m_bubbles.append(bubble);
        }
    }
    placeSelectedBubbles();
}

void ImageCanvas::scrollContentsBy(int dx, int dy)
{
    QGraphicsView::scrollContentsBy(dx, dy);
    placeSelectedBubbles();
}

void ImageCanvas::placeSelectedBubbles()
{
    if (m_bubbles.isEmpty())
        return;
    const auto transform = viewportTransform();
    for (auto* bubble : std::as_const(m_bubbles))
        bubble->placeInViewport(viewport()->rect(), transform.map(bubble->pos()));
}

void ImageCanvas::applyAutomaticFit()
{
    fitInView(m_pixmapItem->boundingRect(), Qt::KeepAspectRatio);
    const int percent = std::clamp(qRound(transform().m11() * 100), 10, 400);
    if (m_zoomPercent != percent) {
        m_zoomPercent = percent;
        emit zoomPercentChanged(percent);
    }
}

void ImageCanvas::applyZoom()
{
    resetTransform();
    const double scaleFactor = static_cast<double>(m_zoomPercent) / 100.0;
    scale(scaleFactor, scaleFactor);
    updateScenePadding();
}

void ImageCanvas::updateScenePadding()
{
    if (m_pixmapItem == nullptr) {
        return;
    }

    const QRectF imageRect = m_pixmapItem->boundingRect();
    const double scaleFactor = std::max(std::abs(transform().m11()), 0.001);
    const double horizontalPadding = static_cast<double>(viewport()->width()) / scaleFactor;
    const double verticalPadding = static_cast<double>(viewport()->height()) / scaleFactor;
    m_scene.setSceneRect(imageRect.adjusted(-horizontalPadding, -verticalPadding, horizontalPadding, verticalPadding));
    placeSelectedBubbles();
}

void ImageCanvas::setZoomPercentAt(int percent, QPointF sceneAnchor, QPointF globalAnchor)
{
    if (m_pixmapItem == nullptr) {
        setZoomPercent(percent);
        return;
    }

    m_hasUserZoom = true;
    m_zoomPercent = std::clamp(percent, 10, 400);
    applyZoom();

    const QPointF currentViewportAnchor = viewport()->mapFromGlobal(globalAnchor.toPoint());
    scrollScenePointToViewportPosition(sceneAnchor, currentViewportAnchor);
    notifyViewportStateChanged();
}

void ImageCanvas::scrollScenePointToViewportPosition(QPointF scenePoint, QPointF viewportPosition)
{
    const QPointF transformedPoint = transform().map(scenePoint);
    horizontalScrollBar()->setValue(qRound(transformedPoint.x() - viewportPosition.x()));
    verticalScrollBar()->setValue(qRound(transformedPoint.y() - viewportPosition.y()));
}

void ImageCanvas::scheduleResizeCenterRestore(QPointF sceneCenter)
{
    m_pendingResizeSceneCenter = sceneCenter;
    if (m_resizeCenterRestoreScheduled) {
        return;
    }

    m_resizeCenterRestoreScheduled = true;
    QTimer::singleShot(0, this, &ImageCanvas::restorePendingResizeCenter);
}

void ImageCanvas::restorePendingResizeCenter()
{
    m_resizeCenterRestoreScheduled = false;
    if (!m_pendingResizeSceneCenter.has_value() || m_pixmapItem == nullptr) {
        m_pendingResizeSceneCenter.reset();
        notifyViewportStateChanged();
        return;
    }

    const QPointF sceneCenter = *m_pendingResizeSceneCenter;
    m_pendingResizeSceneCenter.reset();
    centerOn(sceneCenter);
    notifyViewportStateChanged();
}

void ImageCanvas::scheduleResizeCenterAnchorClear()
{
    const quint64 generation = ++m_resizeAnchorClearGeneration;
    QTimer::singleShot(resizeCenterAnchorClearDelayMs, this, [this, generation]() {
        if (generation == m_resizeAnchorClearGeneration) {
            m_resizeSceneCenterAnchor.reset();
        }
    });
}

void ImageCanvas::notifyViewportStateChanged()
{
    if (m_isDestroying || m_pixmapItem == nullptr) {
        return;
    }
    emit viewportStateChanged(m_zoomPercent, normalizedViewCenter());
}

bool ImageCanvas::isLabelVisible(const labelqt::core::Label& label) const
{
    return labelqt::services::LabelVisibility::isVisible(label, m_visibleGroups);
}

int ImageCanvas::labelIndexAt(QPoint viewportPosition) const
{
    const QList<QGraphicsItem*> hitItems = items(viewportPosition);
    for (QGraphicsItem* item : hitItems) {
        while (item != nullptr) {
            if (item->type() == canvasLabelMarkerItemType()) {
                auto* marker = static_cast<CanvasLabelMarkerItem*>(item);
                return marker->labelIndex();
            }
            item = item->parentItem();
        }
    }
    return -1;
}

bool ImageCanvas::hasMoveLabelModifiers(Qt::KeyboardModifiers modifiers) const
{
    constexpr Qt::KeyboardModifiers relevantModifiers =
        Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier | Qt::MetaModifier;
    return (modifiers & relevantModifiers) == m_moveLabelModifiers;
}

int ImageCanvas::displayNumberForLabel(int index) const
{
    return labelqt::services::LabelVisibility::displayNumber(m_labels, m_visibleGroups, index);
}

QString ImageCanvas::displayTextForLabel(int index) const
{
    if (m_labelTextPreviews.contains(index)) {
        return m_labelTextPreviews.value(index);
    }

    if (index < 0 || index >= m_labels.size()) {
        return {};
    }

    return m_labels.at(index).text();
}

void ImageCanvas::updateHoveredLabelToolTip(const QPoint& viewportPosition, const QPoint& globalPosition)
{
    QStringList lines;
    QSet<int> seenLabels;
    int hoveredLabelIndex = -1;
    const QList<QGraphicsItem*> hoveredItems = items(viewportPosition);
    for (QGraphicsItem* item : hoveredItems) {
        while (item != nullptr && item->type() != canvasLabelMarkerItemType()) {
            item = item->parentItem();
        }
        if (item == nullptr) {
            continue;
        }

        const auto* marker = static_cast<CanvasLabelMarkerItem*>(item);
        const int labelIndex = marker->labelIndex();
        if (seenLabels.contains(labelIndex) || labelIndex < 0 || labelIndex >= m_labels.size()) {
            continue;
        }

        seenLabels.insert(labelIndex);
        const labelqt::core::Label& label = m_labels.at(labelIndex);
        if (!isLabelVisible(label)) {
            continue;
        }
        if (hoveredLabelIndex < 0) {
            hoveredLabelIndex = labelIndex;
        }
        if (m_selectedLabels.contains(labelIndex)) {
            continue;
        }

        const QColor color = styleForGroup(label.group()).groupColor.isValid() ? styleForGroup(label.group()).groupColor
                                                                               : QColor(Qt::black);
        const int displayNumber = displayNumberForLabel(labelIndex);
        if (displayNumber <= 0) {
            continue;
        }
        lines.append(
            canvasLabelBubbleHtml(displayNumber, displayTextForLabel(labelIndex), color, m_textBubbleMaxLineCharacters));
    }
    setHoveredLabelIndex(hoveredLabelIndex);

    if (lines.isEmpty()) {
        hideHoveredLabelToolTip();
        return;
    }

    m_hoverToolTip->setText(lines.join(QStringLiteral("<br/>")));
    m_hoverToolTip->setFont(m_textBubbleFont);
    if (m_hoverOpacityEffect != nullptr) {
        m_hoverOpacityEffect->setOpacity(std::clamp(m_textBubbleOpacity, 0.0, 1.0));
    }
    m_hoverToolTip->adjustSize();
    m_hoverToolTip->move(clampedToolTipGlobalPosition(globalPosition + QPoint(12, 18),
                                                      m_hoverToolTip->size(),
                                                      globalPosition));
    m_hoverToolTip->show();
    m_hoverToolTip->raise();
}

void ImageCanvas::hideHoveredLabelToolTip()
{
    setHoveredLabelIndex(-1);
    if (m_hoverToolTip != nullptr) {
        m_hoverToolTip->hide();
    }
}

void ImageCanvas::setHoveredLabelIndex(int index)
{
    if (m_hoveredLabelIndex == index) {
        return;
    }
    m_hoveredLabelIndex = index;
    emit labelHovered(index);
}

QRectF ImageCanvas::imageClampedSceneRect(QPointF firstScenePosition, QPointF secondScenePosition) const
{
    if (m_pixmapItem == nullptr) {
        return {};
    }

    const QRectF imageRect = m_pixmapItem->boundingRect();
    firstScenePosition.setX(std::clamp(firstScenePosition.x(), imageRect.left(), imageRect.right()));
    firstScenePosition.setY(std::clamp(firstScenePosition.y(), imageRect.top(), imageRect.bottom()));
    secondScenePosition.setX(std::clamp(secondScenePosition.x(), imageRect.left(), imageRect.right()));
    secondScenePosition.setY(std::clamp(secondScenePosition.y(), imageRect.top(), imageRect.bottom()));

    return QRectF(firstScenePosition, secondScenePosition).normalized();
}

QRectF ImageCanvas::normalizedRectFromSceneRect(QRectF sceneRect) const
{
    if (m_pixmapItem == nullptr || sceneRect.isNull()) {
        return {};
    }

    const QRectF imageRect = m_pixmapItem->boundingRect();
    const double left = (sceneRect.left() - imageRect.left()) / imageRect.width();
    const double top = (sceneRect.top() - imageRect.top()) / imageRect.height();
    const double right = (sceneRect.right() - imageRect.left()) / imageRect.width();
    const double bottom = (sceneRect.bottom() - imageRect.top()) / imageRect.height();
    return QRectF(QPointF(std::clamp(left, 0.0, 1.0), std::clamp(top, 0.0, 1.0)),
                  QPointF(std::clamp(right, 0.0, 1.0), std::clamp(bottom, 0.0, 1.0)))
        .normalized();
}

void ImageCanvas::beginSelection(QPoint viewportPosition)
{
    if (m_pixmapItem == nullptr) {
        return;
    }

    resetPointerInteraction();
    hideHoveredLabelToolTip();

    m_pointerState = PointerInteractionState::SelectingRegion;
    m_selectionStartScenePosition = mapToScene(viewportPosition);
    if (m_selectionItem == nullptr) {
        m_selectionItem = m_scene.addRect({}, QPen(QColor(46, 103, 230), 2.0, Qt::DashLine), QColor(46, 103, 230, 40));
        m_selectionItem->setZValue(8.0);
    }
    updateSelection(viewportPosition);
}

void ImageCanvas::updateSelection(QPoint viewportPosition)
{
    if (m_pixmapItem == nullptr || m_selectionItem == nullptr) {
        return;
    }

    const QRectF sceneRect = imageClampedSceneRect(m_selectionStartScenePosition, mapToScene(viewportPosition));
    m_selectionItem->setRect(sceneRect);
    m_normalizedSelectionRect = normalizedRectFromSceneRect(sceneRect);
}

void ImageCanvas::finishSelection(QPoint viewportPosition)
{
    updateSelection(viewportPosition);
    m_pointerState = PointerInteractionState::Idle;

    if (m_selectionItem == nullptr || m_normalizedSelectionRect.width() <= 0.0 ||
        m_normalizedSelectionRect.height() <= 0.0) {
        clearSelection();
        emit selectionChanged({});
        return;
    }

    emit selectionChanged(m_normalizedSelectionRect);
}

void ImageCanvas::clearSelection()
{
    if (m_selectionItem != nullptr) {
        m_scene.removeItem(m_selectionItem);
        delete m_selectionItem;
        m_selectionItem = nullptr;
    }
    m_normalizedSelectionRect = {};
    if (m_pointerState == PointerInteractionState::SelectingRegion) {
        m_pointerState = PointerInteractionState::Idle;
    }
}

bool ImageCanvas::copyImageToClipboard()
{
    if (m_pixmapItem == nullptr) {
        return false;
    }

    const QPixmap pixmap = m_pixmapItem->pixmap();
    if (pixmap.isNull()) {
        return false;
    }

    QRect copyRect = pixmap.rect();
    if (hasSelection()) {
        const QRectF normalizedRect = m_normalizedSelectionRect.normalized();
        const QRectF pixelRect(normalizedRect.left() * pixmap.width(), normalizedRect.top() * pixmap.height(),
                               normalizedRect.width() * pixmap.width(), normalizedRect.height() * pixmap.height());
        copyRect = pixelRect.toAlignedRect().intersected(pixmap.rect());
    }
    if (copyRect.isEmpty()) {
        return false;
    }

    QApplication::clipboard()->setPixmap(pixmap.copy(copyRect));
    return true;
}

void ImageCanvas::updateCursorForInteractionMode()
{
    if (m_interactionMode == InteractionMode::Label) {
        viewport()->setCursor(Qt::OpenHandCursor);
        return;
    }

    viewport()->unsetCursor();
}

void ImageCanvas::resetPointerInteraction()
{
    m_pointerState = PointerInteractionState::Idle;
    m_pendingLabelSelectIndex = -1;
    m_pendingLabelSelectModifiers = Qt::NoModifier;
    m_movingLabelIndexes.clear();
    m_dragDelta = {};
}

QPointF ImageCanvas::markerDragDelta(QPoint viewportPosition) const
{
    return normalizedPositionFromScene(mapToScene(viewportPosition)) -
           m_labels.at(m_pendingLabelSelectIndex).position();
}

QPointF ImageCanvas::displayedPosition(int index) const
{
    const auto position = m_labels.at(index).position();
    if (m_pointerState == PointerInteractionState::MovingLabel &&
        std::ranges::binary_search(m_movingLabelIndexes, index))
        return clampedNormalizedPosition(position + m_dragDelta);
    return position;
}

labelqt::core::LabelGroupStyle ImageCanvas::styleForGroup(const QString& group) const
{
    const int index = static_cast<int>(m_groups.indexOf(group));
    if (index < 0 || index >= static_cast<int>(m_groupStyles.size())) {
        return {QColor(), m_markerDiameterPixels, m_markerFontPointSize, labelqt::core::MarkerShape::Circle};
    }
    return m_groupStyles.at(index);
}

QPointF ImageCanvas::normalizedPositionFromScene(QPointF scenePosition) const
{
    if (m_pixmapItem == nullptr) {
        return QPointF(0.0, 0.0);
    }

    const QRectF rect = m_pixmapItem->boundingRect();
    const double x = (scenePosition.x() - rect.left()) / rect.width();
    const double y = (scenePosition.y() - rect.top()) / rect.height();
    return QPointF(std::clamp(x, 0.0, 1.0), std::clamp(y, 0.0, 1.0));
}
