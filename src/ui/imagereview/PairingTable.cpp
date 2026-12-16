#include "PairingTable.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QDrag>
#include <QDropEvent>
#include <QHeaderView>
#include <QMimeData>
#include <QPainter>
#include <QStyledItemDelegate>

namespace pairingui {
using labelqt::core::MatchBasis;
namespace {
// The table requests large page thumbnails. Limit only status decorations in
// logical pixels, letting QIcon select the mode and screen resolution at paint time.
constexpr int statusRole = Qt::UserRole + 1;
constexpr QSize statusSize(18, 18);

class PairingCell final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;

protected:
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        if (index.data(statusRole).toBool())
            option->decorationSize = statusSize;
        QStyledItemDelegate::initStyleOption(option, index);
    }
};

class PageTile final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QSize sizeHint(const QStyleOptionViewItem& opt, const QModelIndex&) const override
    {
        return {std::max(128, opt.decorationSize.width() + 28),
                opt.decorationSize.height() + opt.fontMetrics.height() + 14};
    }
    void paint(QPainter* painter, const QStyleOptionViewItem& opt, const QModelIndex& idx) const override
    {
        painter->save();
        const auto bounds = opt.rect.adjusted(3, 3, -3, -3);
        const bool selected = opt.state.testFlag(QStyle::State_Selected);
        if (selected || opt.state.testFlag(QStyle::State_MouseOver))
            painter->fillRect(bounds, selected ? opt.palette.highlight() : opt.palette.alternateBase());
        const auto textHeight = opt.fontMetrics.height() + 4;
        const auto photo = bounds.adjusted(2, 2, -2, -textHeight);
        const auto icon = idx.data(Qt::DecorationRole).value<QIcon>();
        const bool status = idx.data(statusRole).toBool();
        const auto target = status ? QStyle::alignedRect(opt.direction, Qt::AlignCenter, statusSize, photo) : photo;
        icon.paint(painter, target, Qt::AlignCenter, selected && status ? QIcon::Selected : QIcon::Normal);
        painter->setPen(selected ? opt.palette.highlightedText().color() : opt.palette.text().color());
        painter->drawText(bounds.adjusted(2, bounds.height() - textHeight, -2, 0), Qt::AlignCenter,
                          opt.fontMetrics.elidedText(idx.data().toString(), Qt::ElideMiddle, bounds.width() - 4));
        painter->restore();
    }
};
} // namespace
Pages::Pages(Draft& draft, Mode mode, QWidget* parent) : QAbstractTableModel(parent), m_draft(draft), m_mode(mode)
{
    if (auto* view = qobject_cast<QAbstractItemView*>(parent))
        view->setItemDelegate(new PageTile(view));
    auto palette = parent->palette();
    palette.setColor(QPalette::ButtonText, palette.highlight().color());
    m_link = workspaceui::icon("link-2", palette);
    m_fixed = workspaceui::icon("map-pin", palette);
    palette.setColor(QPalette::ButtonText,
                     palette.window().color().lightness() < 128 ? QColor("#ffc857") : QColor("#a96200"));
    m_warning = workspaceui::icon("triangle-alert", palette);
}

void Pages::showRows(QList<int> indexes)
{
    beginResetModel();
    m_indexes = std::move(indexes);
    endResetModel();
}

int Pages::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_indexes.size());
}
int Pages::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : m_mode == Pairs ? 4 : 1;
}

QVariant Pages::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (role != Qt::DisplayRole)
        return {};
    if (orientation == Qt::Vertical)
        return sourceRow(section) + 1;
    switch (section) {
    case 0:
        return QCoreApplication::translate("Pairing", "A  Original");
    case 2:
        return QCoreApplication::translate("Pairing", "B  Result");
    default:
        return {};
    }
}

QPixmap Pages::thumbnail(bool original, int page) const
{
    const auto key = original ? page : ~page;
    if (const auto* cached = m_cache.object(key))
        return *cached;
    const auto* p = m_draft.page(original, page);
    if (!p || p->size.isEmpty() || p->digest.isEmpty())
        return {};
    // Decode at most one visible thumbnail per view; a fast scroll never queues the entire book.
    if (!m_busy) {
        m_busy = true;
        m_loader.request(p, {240, 320}, [this, key](const QString&, const QImage& image) {
            m_cache.insert(key, new QPixmap(QPixmap::fromImage(image)));
            m_busy = false;
            if (auto* view = qobject_cast<QAbstractItemView*>(parent()))
                view->viewport()->update();
            else if (rowCount()) {
                auto* self = const_cast<Pages*>(this);
                emit self->dataChanged(index(0, 0), index(rowCount() - 1, columnCount() - 1), {Qt::DecorationRole});
            }
        });
    }
    return {};
}

QVariant Pages::data(const QModelIndex& index, int role) const
{
    const int id = sourceRow(index.row());
    if (!index.isValid() || id < 0)
        return {};
    const auto row = m_draft.rows().value(id);
    const bool paired = row.a >= 0 && row.b >= 0;
    const bool pinned = row.basis == MatchBasis::Manual;
    const int col = index.column();
    if (role == Qt::ForegroundRole && m_mode == Pairs && !paired)
        return static_cast<QWidget*>(parent())->palette().window().color().lightness() < 128 ? QColor("#ffc857")
                                                                                             : QColor("#995800");
    if (m_mode == Pairs && col == 1) {
        if (role == statusRole)
            return paired;
        if (role == Qt::DecorationRole && paired)
            return pinned ? m_fixed : m_link;
        return {};
    }
    if (m_mode == Pairs && col == 3) {
        if (role != Qt::DisplayRole)
            return {};
        if (pinned)
            return QCoreApplication::translate("Pairing", "Pinned");
        if (paired && m_draft.modified(id))
            return QCoreApplication::translate("Pairing", "Changed");
        if (const auto label = Draft::inferenceLabel(row.basis); !label.isEmpty())
            return label;
        return paired ? QCoreApplication::translate("Pairing", "Paired")
                      : QCoreApplication::translate("Pairing", "Unpaired");
    }
    const bool original = m_mode == Originals || (m_mode == Pairs && col == 0);
    const int page = m_mode == Pairs ? (original ? row.a : row.b) : id;
    const auto* p = m_draft.page(original, page);
    if (role == statusRole)
        return p && p->size.isEmpty();
    if (role == Qt::ToolTipRole || role == Qt::DisplayRole) {
        if (!p)
            return original ? QCoreApplication::translate("Pairing", "+ Choose original")
                            : QCoreApplication::translate("Pairing", "+ Choose result");
        return p->name;
    }
    if (role == Qt::DecorationRole && p) {
        if (p->size.isEmpty())
            return m_warning;
        if (thumbnails) {
            const auto pixmap = thumbnail(original, page);
            if (!pixmap.isNull())
                return QIcon(pixmap);
        }
    }
    return {};
}

Qt::ItemFlags Pages::flags(const QModelIndex& index) const
{
    auto flags = QAbstractTableModel::flags(index);
    if (m_mode == Pairs && index.isValid()) {
        const auto row = m_draft.rows().value(sourceRow(index.row()));
        if (row.basis != MatchBasis::Manual) {
            if (index.column() == 2 && row.b >= 0)
                flags |= Qt::ItemIsDragEnabled;
            if (row.a >= 0)
                flags |= Qt::ItemIsDropEnabled;
        }
    }
    return flags;
}

Table::Table(Pages& pages, QWidget* parent) : QTableView(parent), m_pages(pages)
{
    setModel(&pages);
    setItemDelegate(new PairingCell(this));
    setEditTriggers(NoEditTriggers);
    setSelectionBehavior(SelectRows);
    setSelectionMode(ExtendedSelection);
    setVerticalScrollMode(ScrollPerPixel);
    setTextElideMode(Qt::ElideMiddle);
    setShowGrid(false);
    setAlternatingRowColors(true);
    setDragDropMode(DragDrop);
    horizontalHeader()->setSectionResizeMode(QHeaderView::Stretch);
    horizontalHeader()->setMinimumSectionSize(26);
    for (int col : {1, 3})
        horizontalHeader()->setSectionResizeMode(col, QHeaderView::Fixed);
    setColumnWidth(1, 32);
    setColumnWidth(3, std::max({fontMetrics().horizontalAdvance(QCoreApplication::translate("Pairing", "Unpaired")),
                                fontMetrics().horizontalAdvance(Draft::inferenceLabel(MatchBasis::Number)),
                                fontMetrics().horizontalAdvance(Draft::inferenceLabel(MatchBasis::Order))}) +
                          36);
    verticalHeader()->setSectionResizeMode(QHeaderView::Fixed);
}
void Table::startDrag(Qt::DropActions)
{
    if (currentIndex().column() != 2 || !currentIndex().flags().testFlag(Qt::ItemIsDragEnabled))
        return;
    m_from = m_pages.sourceRow(currentIndex().row());
    QDrag drag(this);
    auto* mime = new QMimeData;
    mime->setData("application/x-labelqt-result", QByteArray::number(m_from));
    drag.setMimeData(mime);
    drag.setPixmap(currentIndex().data(Qt::DecorationRole).value<QIcon>().pixmap(64));
    drag.exec(Qt::MoveAction);
    m_from = -1;
}
void Table::dragEnterEvent(QDragEnterEvent* e)
{
    if (e->source() == this && m_from >= 0)
        e->acceptProposedAction();
}
void Table::dragMoveEvent(QDragMoveEvent* e)
{
    const auto index = indexAt(e->position().toPoint());
    if (e->source() == this && index.flags().testFlag(Qt::ItemIsDropEnabled) &&
        m_pages.sourceRow(index.row()) != m_from) {
        setCurrentIndex(index);
        e->acceptProposedAction();
    }
    else
        e->ignore();
}
void Table::dropEvent(QDropEvent* e)
{
    const auto index = indexAt(e->position().toPoint());
    const int to = m_pages.sourceRow(index.row());
    if (e->source() != this || !index.isValid() || !index.flags().testFlag(Qt::ItemIsDropEnabled) || to == m_from ||
        m_from < 0)
        return;
    e->acceptProposedAction();
    if (moveResult)
        moveResult(m_from, to);
}
} // namespace pairingui
