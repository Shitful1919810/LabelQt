#pragma once

#include "services/imagereview/ImageReviewPair.h"
#include "ui/canvas/ImageCanvas.h"
#include <optional>

// Keep the editor's scroll-hand and marker behaviour, but use a continuous paired viewport.
class ReviewCanvas final : public ImageCanvas {
    Q_OBJECT
public:
    void setAnnotations(const QVariantList& issues, bool marking);
signals:
    void selected(QRectF region);
    void activated(int number);

public:
    explicit ReviewCanvas(labelqt::services::ReviewViewport& view, QWidget* parent);
    void display(const QString& path, const QImage& image, const QVector<labelqt::core::Label>& labels);
    QSizeF imageSize() const
    {
        return m_size;
    }

protected:
    void keyPressEvent(QKeyEvent* event) override;
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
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
    QPoint scrollPosition() const;
    void syncPan(QPoint before);
    void projectView();
    labelqt::services::ReviewViewport& m_view;
    QSizeF m_size;
};
