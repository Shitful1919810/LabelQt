#include "PageThumbnailView.h"

#include "PageOrderListModel.h"
#include "services/io/ImagePageCache.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QCache>
#include <QDropEvent>
#include <QFutureWatcher>
#include <QPainter>
#include <QStyledItemDelegate>
#include <QtConcurrentRun>

namespace {
class TileDelegate final : public QStyledItemDelegate {
public:
    explicit TileDelegate(QWidget* viewport)
        : QStyledItemDelegate(viewport), m_warning(workspaceui::icon("triangle-alert", viewport->palette()))
    {
        connect(&m_load, &QFutureWatcherBase::finished, this, [this, viewport] {
            auto result = m_load.result();
            const auto key = result.path;
            m_cache.insert(key, new labelqt::services::ImagePageLoadResult(std::move(result)));
            m_busy = false;
            viewport->update();
        });
    }

    ~TileDelegate() override
    {
        disconnect(&m_load, nullptr, this, nullptr);
    }

    int tileWidth{PageThumbnailView::defaultTileWidth};

    QSize sizeHint(const QStyleOptionViewItem& option, const QModelIndex&) const override
    {
        return {tileWidth, tileWidth * 6 / 5 + 6 + option.fontMetrics.height() * 2};
    }

    void paint(QPainter* painter, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override
    {
        const auto path = idx.data(PageOrderListModel::PreviewPathRole).toString();
        const auto pending = idx.siblingAtColumn(PageOrderListModel::RenamePreviewColumn).data().toString();
        const auto name = idx.data().toString();
        const bool selected = opt.state.testFlag(QStyle::State_Selected);
        const auto& palette = opt.palette;
        painter->save();
        painter->setClipRect(opt.rect);
        const auto tile = opt.rect.adjusted(6, 6, -6, -6);
        const auto photo = tile.adjusted(1, 1, -1, -opt.fontMetrics.height() * 2 - 10);
        painter->setRenderHint(QPainter::Antialiasing);
        auto fill = palette.highlight().color();
        fill.setAlpha(36);
        painter->setBrush(selected ? fill : palette.base().color());
        painter->setPen(
            QPen(selected || opt.state.testFlag(QStyle::State_MouseOver) ? palette.highlight() : palette.mid(),
                 selected ? 2 : 1));
        painter->drawRoundedRect(tile, 7, 7);
        const auto preview = photo.adjusted(7, 7, -7, -7);
        const auto* cached = m_cache.object(path);
        if (cached) {
            const auto* image = &cached->image;
            if (image->isNull()) {
                m_warning.paint(painter, QRect(preview.center() - QPoint(14, 14), QSize(28, 28)));
            }
            else {
                QRect rect({}, image->size().scaled(preview.size(), Qt::KeepAspectRatio));
                rect.moveCenter(preview.center());
                painter->setRenderHint(QPainter::SmoothPixmapTransform);
                painter->drawImage(rect, *image);
            }
        }
        else if (!m_busy) {
            // Only decode one visible tile at a time; scrolling cannot queue a whole book.
            m_busy = true;
            m_load.setFuture(QtConcurrent::run([path] {
                using namespace labelqt::services;
                try {
                    return ImagePageCache::previewLoader(32LL * 1024 * 1024)(path, {280, 288});
                }
                catch (...) {
                    ImagePageLoadResult failure;
                    failure.path = path;
                    return failure;
                }
            }));
        }
        painter->setPen(palette.text().color());
        QRect line(preview.left(), photo.bottom() + 4, preview.width(), opt.fontMetrics.height());
        auto draw = [&](const QString& text) {
            painter->drawText(line, Qt::AlignCenter, opt.fontMetrics.elidedText(text, Qt::ElideMiddle, line.width()));
            line.translate(0, line.height());
        };
        const auto original = idx.siblingAtColumn(PageOrderListModel::OriginalIndexColumn).data().toString();
        draw(original.isEmpty() ? name : QStringLiteral("%1   %2").arg(idx.row() + 1).arg(name));
        if (!pending.isEmpty())
            draw(pending);
        else if (!original.isEmpty())
            draw(QStringLiteral("%1  %2").arg(
                idx.model()->headerData(PageOrderListModel::OriginalIndexColumn, Qt::Horizontal).toString(), original));
        else if (cached && !cached->originalSize.isEmpty())
            draw(QStringLiteral("%1 × %2").arg(cached->originalSize.width()).arg(cached->originalSize.height()));
        painter->restore();
    }

private:
    QIcon m_warning;
    mutable QCache<QString, labelqt::services::ImagePageLoadResult> m_cache{128};
    mutable QFutureWatcher<labelqt::services::ImagePageLoadResult> m_load;
    mutable bool m_busy{false};
};
} // namespace

PageThumbnailView::PageThumbnailView(QWidget* parent) : QListView(parent)
{
    setObjectName("pageThumbnailView");
    // Wrap an ordered list: IconMode moves icons in free space instead of inserting rows.
    setFlow(LeftToRight);
    setWrapping(true);
    setResizeMode(Adjust);
    setMouseTracking(true);
    setUniformItemSizes(true);
    setItemDelegate(new TileDelegate(viewport()));
    setVerticalScrollMode(ScrollPerPixel);
}

void PageThumbnailView::dropEvent(QDropEvent* event)
{
    if (dragDropMode() != InternalMove || event->source() != this) {
        event->ignore();
        return;
    }
    // The wrapped list paints a vertical insertion line, but Qt's fallback drop uses Y.
    const auto point = event->position().toPoint();
    const auto target = indexAt(point);
    int row = model()->rowCount();
    if (target.isValid()) {
        const bool rightHalf = point.x() >= visualRect(target).center().x();
        row = target.row() + (rightHalf != isRightToLeft() ? 1 : 0);
    }
    if (model()->dropMimeData(event->mimeData(), Qt::MoveAction, row, 0, {})) {
        event->setDropAction(Qt::MoveAction);
        event->accept();
    }
    else {
        event->ignore();
    }
    stopAutoScroll();
    setState(NoState);
    viewport()->update();
}

void PageThumbnailView::setTileWidth(int width)
{
    auto* tiles = static_cast<TileDelegate*>(itemDelegate());
    tiles->tileWidth = width;
    doItemsLayout();
    viewport()->update();
}
