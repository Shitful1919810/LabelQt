#pragma once

#include "services/imagereview/ImageReviewPair.h"
#include "ui/canvas/ImageCanvas.h"

// Keep the editor's scroll-hand and marker behaviour, but use a continuous paired viewport.
class ReviewCanvas final : public ImageCanvas {
public:
    explicit ReviewCanvas(labelqt::services::ReviewViewport& view, QWidget* parent);
    void display(const QString& path, const QImage& image, const QVector<labelqt::core::Label>& labels);
    QSizeF imageSize() const
    {
        return m_size;
    }

protected:
    void wheelEvent(QWheelEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

private:
    void projectView();
    labelqt::services::ReviewViewport& m_view;
    QSizeF m_size;
};
