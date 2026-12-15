#include "ui/canvas/ImagePageViewController.h"

#include "core/Project.h"
#include "ui/canvas/ImageCanvas.h"

#include <QImage>
#include <utility>

ImagePageViewController::ImagePageViewController(QObject* parent) : QObject(parent)
{
    m_focusTimer.setSingleShot(true);
    connect(&m_focusTimer, &QTimer::timeout, this, [this] {
        const auto* focus = std::get_if<PendingLabelFocus>(&m_pendingView);
        if (!focus || !m_canvas || m_pendingImageRequestId != 0)
            return;
        const auto target = *focus;
        m_pendingView = {};
        if (const auto* image = currentImage(); image && image->id == target.pageId)
            m_canvas->centerOnSelectedLabel(target.labelId);
    });
}

void ImagePageViewController::setCanvas(ImageCanvas* canvas)
{
    m_pendingView = {};
    if (m_canvas != nullptr)
        disconnect(m_canvas, nullptr, this, nullptr);
    m_canvas = canvas;
    if (m_canvas != nullptr) {
        connect(m_canvas, &ImageCanvas::manualViewChangeRequested, this, [this] { m_pendingView = {}; });
    }
}

void ImagePageViewController::setCache(labelqt::services::ImagePageCache* cache)
{
    if (m_cache == cache) {
        return;
    }
    if (m_cache != nullptr) {
        disconnect(m_cache, nullptr, this, nullptr);
    }
    m_cache = cache;
    if (m_cache != nullptr) {
        connect(m_cache, &labelqt::services::ImagePageCache::imageLoaded, this,
                &ImagePageViewController::handleImageLoaded);
    }
}

void ImagePageViewController::setProjectProvider(std::function<const labelqt::core::Project&()> projectProvider)
{
    m_projectProvider = std::move(projectProvider);
}

void ImagePageViewController::setCurrentImageIndexProvider(std::function<int()> currentImageIndexProvider)
{
    m_currentImageIndexProvider = std::move(currentImageIndexProvider);
}

void ImagePageViewController::setPreviewTargetSizeProvider(std::function<QSize()> previewTargetSizeProvider)
{
    m_previewTargetSizeProvider = std::move(previewTargetSizeProvider);
}

void ImagePageViewController::clear()
{
    m_pendingImageRequestId = 0;
    m_pendingImagePath.clear();
    m_pendingView = {};
    if (m_canvas != nullptr) {
        m_canvas->setImage(QString(), QImage(), {});
    }
}

const labelqt::core::ImageEntry* ImagePageViewController::currentImage() const
{
    if (!m_projectProvider || !m_currentImageIndexProvider)
        return nullptr;
    const auto& images = m_projectProvider().images();
    const int index = m_currentImageIndexProvider();
    return index >= 0 && index < images.size() ? &images.at(index) : nullptr;
}

void ImagePageViewController::displayCurrentImage()
{
    m_pendingView = {};
    const auto* image = currentImage();
    if (!m_canvas || !m_cache || !image) {
        clear();
        return;
    }

    const QSize targetSize = previewTargetSize();
    if (auto cachedImage = m_cache->cachedImage(image->path, targetSize)) {
        m_pendingImageRequestId = 0;
        m_pendingImagePath.clear();
        m_canvas->setImage(cachedImage->path, cachedImage->image, image->labels);
        preloadAdjacentImages();
        return;
    }

    m_canvas->setImageLoading(image->path, image->labels);
    m_pendingImagePath = image->path;
    m_pendingImageRequestId = m_cache->requestImage(image->path, targetSize);
}

void ImagePageViewController::refreshCurrentLabels()
{
    if (const auto* image = currentImage(); m_canvas && image)
        m_canvas->setLabels(image->labels);
}

void ImagePageViewController::preloadAdjacentImages()
{
    if (m_cache == nullptr || !m_projectProvider || !m_currentImageIndexProvider) {
        return;
    }

    const labelqt::core::Project& project = m_projectProvider();
    const int imageIndex = m_currentImageIndexProvider();
    if (imageIndex < 0 || imageIndex >= project.images().size()) {
        return;
    }

    QStringList paths;
    const QVector<labelqt::core::ImageEntry>& images = project.images();
    if (imageIndex > 0) {
        paths.append(images.at(imageIndex - 1).path);
    }
    if (imageIndex + 1 < images.size()) {
        paths.append(images.at(imageIndex + 1).path);
    }
    m_cache->preloadImages(paths, previewTargetSize());
}

void ImagePageViewController::handleImageLoaded(quint64 requestId, const labelqt::services::ImagePageLoadResult& result)
{
    if (!m_canvas || requestId == 0 || requestId != m_pendingImageRequestId || result.path != m_pendingImagePath) {
        return;
    }

    const auto* image = currentImage();
    if (!image || image->path != result.path) {
        return;
    }

    m_pendingImageRequestId = 0;
    m_pendingImagePath.clear();
    m_canvas->setImage(result.path, result.image, image->labels);
    applyPendingView();
    preloadAdjacentImages();
}

void ImagePageViewController::locateLabel(int index)
{
    const auto* image = currentImage();
    if (!m_canvas || !image || index < 0 || index >= image->labels.size())
        return;
    // Row numbers can change while decoding. Only follow the original, still-selected label.
    m_pendingView = PendingLabelFocus{image->id, image->labels.at(index).id()};
    if (m_pendingImageRequestId == 0)
        applyPendingView();
}

void ImagePageViewController::restoreViewAfterCurrentImageDisplayed(int zoomPercent, QPointF normalizedCenter)
{
    m_pendingView = PendingViewRestore{zoomPercent, normalizedCenter};
    if (m_pendingImageRequestId == 0) {
        applyPendingView();
    }
}

void ImagePageViewController::applyPendingView()
{
    if (!m_canvas)
        return;
    if (const auto* restore = std::get_if<PendingViewRestore>(&m_pendingView)) {
        const auto view = *restore;
        m_pendingView = {};
        m_canvas->restoreView(view.zoomPercent, view.normalizedCenter);
        emit viewRestored(m_canvas->zoomPercent());
    }
    else if (std::holds_alternative<PendingLabelFocus>(m_pendingView)) {
        // Installing the pixmap can queue a scrollbar layout that changes the viewport size.
        m_focusTimer.start(0);
    }
}

QSize ImagePageViewController::previewTargetSize() const
{
    if (m_previewTargetSizeProvider) {
        return m_previewTargetSizeProvider();
    }
    return {};
}
