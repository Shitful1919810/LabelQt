#pragma once

#include "services/imagereview/ImageReviewPair.h"
#include "ui/canvas/ImageCanvas.h"
#include <QPointer>
#include <optional>

class ReviewCanvas;

// Both panes participate in one mouse gesture, even if Qt redirects events when a pane hides.
class ReviewPanGesture {
public:
    void begin(ReviewCanvas* canvas, const QMouseEvent& event);
    void transferTo(ReviewCanvas* canvas);
    bool move(const QMouseEvent& event);
    void cancel();
    bool activeOn(const ReviewCanvas* canvas) const
    {
        return m_target == canvas;
    }
    bool release(Qt::MouseButton button);

private:
    QPointer<ReviewCanvas> m_target;
    QPointF m_lastGlobal;
    Qt::MouseButton m_button{Qt::NoButton};
};

class ReviewCanvas final : public ImageCanvas {
    Q_OBJECT
public:
    void cancelRegion();
    void setAnnotations(const QVariantList& issues, bool marking);
signals:
    void selected(QRectF region);
    void activated(int number);

public:
    explicit ReviewCanvas(labelqt::services::ReviewViewport& view, ReviewPanGesture& pan, QWidget* parent);
    void display(const QString& path, const QImage& image, const QVector<labelqt::core::Label>& labels);
    QSizeF imageSize() const
    {
        return m_size;
    }

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseDoubleClickEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
    void hideEvent(QHideEvent* event) override;
    void wheelEvent(QWheelEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    struct Mark {
        QRectF region;
        int number;
    };
    QList<Mark> m_marks;
    bool m_marking{};
    std::optional<QPointF> m_origin;
    QPointF m_end;
    QPointF normalized(QPoint point) const;
    QRectF box(const QRectF& rect) const;
    QRect badge(const Mark& mark) const;
    friend class ReviewPanGesture;
    void updatePointer();
    void panBy(QPointF delta);
    ReviewPanGesture& m_pan;
    void projectView();
    labelqt::services::ReviewViewport& m_view;
    QSizeF m_size;
};
