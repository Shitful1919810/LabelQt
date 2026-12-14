#include "ui/project/PageOrderListModel.h"

#include <QColor>
#include <QDataStream>
#include <QFileInfo>
#include <QIODevice>
#include <QMimeData>
#include <QSet>

#include <algorithm>
#include <utility>

namespace {
const char* pageOrderMimeType = "application/x-labelqt-page-order-rows";
}

PageOrderListModel::PageOrderListModel(const labelqt::core::Project& project, QObject* parent)
    : QAbstractTableModel(parent), m_draft(project)
{
}

QVector<int> PageOrderListModel::pageOrder() const
{
    return m_draft.order();
}

QVector<int> PageOrderListModel::lastMovedSourceIndexes() const
{
    return m_lastMovedSourceIndexes;
}

int PageOrderListModel::sourceIndexForRow(int row) const
{
    if (row < 0 || row >= m_draft.order().size()) {
        return -1;
    }
    return m_draft.order().at(row);
}

int PageOrderListModel::rowForSourceIndex(int sourceIndex) const
{
    return static_cast<int>(m_draft.order().indexOf(sourceIndex));
}

void PageOrderListModel::refreshAllRows()
{
    if (m_draft.order().isEmpty()) {
        return;
    }

    emit dataChanged(index(0, 0), index(static_cast<int>(m_draft.order().size()) - 1, ColumnCount - 1),
                     {Qt::DisplayRole, Qt::ToolTipRole, Qt::ForegroundRole, PreviewPathRole});
}

void PageOrderListModel::setRenamePlan(const labelqt::services::ProjectImageRenamePlan& plan)
{
    m_renameItemsBySourceIndex.clear();
    for (const labelqt::services::ProjectImageRenameItem& item : plan.items) {
        if (item.imageIndex >= 0) {
            m_renameItemsBySourceIndex.insert(item.imageIndex, item);
        }
    }
    if (rowCount() > 0)
        emit dataChanged(index(0, RenameStatusColumn), index(rowCount() - 1, RenameStatusColumn),
                         {Qt::DisplayRole, Qt::ToolTipRole, Qt::ForegroundRole});
}

void PageOrderListModel::setPendingRenamePlan(const labelqt::services::ProjectImageRenamePlan& plan)
{
    const auto before = m_draft.state();
    if (m_draft.queue(plan))
        rememberChange(before);
}

void PageOrderListModel::clearPendingRenamePlan()
{
    clearPendingSourceIndexes(m_draft.order());
}

void PageOrderListModel::clearPendingSourceIndexes(const QVector<int>& indexes)
{
    const auto before = m_draft.state();
    m_draft.clearPending(indexes);
    rememberChange(before);
}

const labelqt::services::PageManagementDraft& PageOrderListModel::draft() const
{
    return m_draft;
}
labelqt::core::UndoStack& PageOrderListModel::undoStack()
{
    return m_undo;
}

void PageOrderListModel::restoreDraft(const DraftState& state, const QVector<int>& selection)
{
    const bool reset = state.order != m_draft.order();
    if (reset) {
        beginResetModel();
        m_lastMovedSourceIndexes = selection;
        m_orderId = QUuid::createUuid();
    }
    m_draft.restore(state);
    if (reset)
        endResetModel();
    else
        refreshAllRows();
    emit draftChanged();
}

void PageOrderListModel::rememberChange(const DraftState& before, const QVector<int>& undoSelection)
{
    const auto after = m_draft.state();
    if (before == after)
        return;

    m_undo.push(
        tr("Edit page draft"), [this, before, undoSelection] { restoreDraft(before, undoSelection); },
        [this, after, selection = m_lastMovedSourceIndexes] { restoreDraft(after, selection); });
    if (before.order == after.order)
        refreshAllRows();
    emit draftChanged();
}

void PageOrderListModel::moveSourceIndexes(QVector<int> sourceIndexes, int delta)
{
    if (delta == 0 || sourceIndexes.isEmpty()) {
        return;
    }

    const QSet<int> selectedSourceIndexes(sourceIndexes.cbegin(), sourceIndexes.cend());
    QVector<int> reordered = m_draft.order();
    if (delta < 0) {
        for (int i = 1; i < reordered.size(); ++i) {
            if (selectedSourceIndexes.contains(reordered.at(i)) &&
                !selectedSourceIndexes.contains(reordered.at(i - 1))) {
                std::swap(reordered[i], reordered[i - 1]);
            }
        }
    }
    else {
        for (int i = static_cast<int>(reordered.size()) - 2; i >= 0; --i) {
            if (selectedSourceIndexes.contains(reordered.at(i)) &&
                !selectedSourceIndexes.contains(reordered.at(i + 1))) {
                std::swap(reordered[i], reordered[i + 1]);
            }
        }
    }

    resetOrder(std::move(reordered), sourceIndexes);
}

void PageOrderListModel::removeSourceIndexes(QVector<int> sourceIndexes)
{
    if (sourceIndexes.isEmpty()) {
        return;
    }

    const QSet<int> removed(sourceIndexes.cbegin(), sourceIndexes.cend());
    QVector<int> reordered;
    reordered.reserve(m_draft.order().size());
    qsizetype firstRemoved = -1;
    for (const int source : m_draft.order()) {
        if (!removed.contains(source))
            reordered.append(source);
        else if (firstRemoved < 0)
            firstRemoved = reordered.size();
    }
    if (firstRemoved < 0)
        return;
    QVector<int> nextSelection;
    if (!reordered.isEmpty())
        nextSelection.append(reordered.at(std::min(firstRemoved, reordered.size() - 1)));
    resetOrder(std::move(reordered), nextSelection, sourceIndexes);
}

int PageOrderListModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_draft.order().size());
}

int PageOrderListModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : ColumnCount;
}

labelqt::core::ImageEntry PageOrderListModel::previewImage(int sourceIndex) const
{
    auto image = m_draft.project().images().value(sourceIndex);
    const auto pending = m_draft.pendingItem(sourceIndex);
    if (pending.referenceOnly && pending.isChanged() && pending.isValid()) {
        image.name = pending.newName;
        image.path = pending.newPath;
    }
    return image;
}

QVariant PageOrderListModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() < 0 || index.row() >= m_draft.order().size() || index.column() < 0 ||
        index.column() >= ColumnCount) {
        return {};
    }

    const int sourceIndex = m_draft.order().at(index.row());
    if (sourceIndex < 0 || sourceIndex >= m_draft.project().images().size()) {
        return {};
    }

    const labelqt::core::ImageEntry& image = m_draft.project().images().at(sourceIndex);
    if (role == PreviewPathRole)
        return previewImage(sourceIndex).path;
    if (role == Qt::UserRole)
        return sourceIndex;
    const bool text = role == Qt::DisplayRole || role == Qt::ToolTipRole;
    if (index.column() != RenameStatusColumn) {
        if (!text)
            return {};
        if (index.column() == RenamePreviewColumn) {
            const auto pending = m_draft.pendingItem(sourceIndex);
            return pending.included ? pending.newName : QString{};
        }
        if (index.column() == OriginalIndexColumn && role == Qt::DisplayRole)
            return QString::number(sourceIndex + 1).rightJustified(3, QLatin1Char('0'));
        return image.name.isEmpty() ? image.path : image.name;
    }

    if (!text && role != Qt::ForegroundRole)
        return {};
    const auto item = m_renameItemsBySourceIndex.value(sourceIndex);
    const bool missing = !item.included && !QFileInfo::exists(image.path);
    if (role == Qt::ForegroundRole)
        return missing || !item.error.isEmpty() ? QVariant(QColor(Qt::red)) : QVariant{};
    if (!item.included)
        return missing ? tr("Image missing") : tr("Not selected");
    if (!item.error.isEmpty())
        return item.error;
    if (!item.isChanged())
        return tr("Unchanged");
    return item.referenceOnly ? tr("Will point to %1").arg(item.newName)
                              : tr("Will be renamed to %1").arg(item.newName);
}

QVariant PageOrderListModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation == Qt::Vertical && role == Qt::DisplayRole && section >= 0 && section < rowCount())
        return QString::number(section + 1).rightJustified(3, '0');
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole) {
        return {};
    }

    switch (section) {
    case ImageNameColumn:
        return tr("Current image");
    case RenamePreviewColumn:
        return tr("Pending target");
    case RenameStatusColumn:
        return tr("Input preview");
    case OriginalIndexColumn:
        return tr("Original #");
    default:
        return {};
    }
}

Qt::ItemFlags PageOrderListModel::flags(const QModelIndex& index) const
{
    if (!index.isValid()) {
        return Qt::ItemIsDropEnabled;
    }
    return Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsDragEnabled;
}

QStringList PageOrderListModel::mimeTypes() const
{
    return {QString::fromLatin1(pageOrderMimeType)};
}

QMimeData* PageOrderListModel::mimeData(const QModelIndexList& indexes) const
{
    QSet<int> rows;
    for (const auto& index : indexes) {
        if (index.isValid() && index.model() == this)
            rows.insert(index.row());
    }
    if (rows.isEmpty())
        return nullptr;

    QByteArray payload;
    QDataStream stream(&payload, QIODevice::WriteOnly);
    stream << m_orderId;
    for (const int row : rows)
        stream << qint32(row);
    auto* mimeData = new QMimeData;
    mimeData->setData(QString::fromLatin1(pageOrderMimeType), payload);
    return mimeData;
}

bool PageOrderListModel::dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                                      const QModelIndex& parent)
{
    if (action == Qt::IgnoreAction)
        return true;
    if (action != Qt::MoveAction || !data || column < -1 || column >= ColumnCount ||
        (parent.isValid() && parent.model() != this))
        return false;

    const int destination = row == -1 ? (parent.isValid() ? parent.row() : rowCount()) : row;
    if (destination < 0 || destination > rowCount())
        return false;

    // A reset invalidates row numbers. Reject stale or foreign drags before decoding any rows.
    QDataStream stream(data->data(QString::fromLatin1(pageOrderMimeType)));
    QUuid orderId;
    stream >> orderId;
    if (stream.status() != QDataStream::Ok || orderId != m_orderId)
        return false;

    QSet<int> sources;
    int firstRow = destination;
    while (!stream.atEnd()) {
        qint32 sourceRow;
        stream >> sourceRow;
        if (stream.status() != QDataStream::Ok || sourceRow < 0 || sourceRow >= rowCount())
            return false;
        const int source = sourceIndexForRow(sourceRow);
        if (sources.contains(source))
            return false;
        sources.insert(source);
        if (sourceRow < destination)
            --firstRow;
    }
    return moveToRow(sources.values(), firstRow);
}

bool PageOrderListModel::moveToRow(const QVector<int>& sourceIndexes, int firstRow)
{
    const QSet<int> selected(sourceIndexes.cbegin(), sourceIndexes.cend());
    QVector<int> moved, remaining;
    for (int source : m_draft.order())
        (selected.contains(source) ? moved : remaining).append(source);
    if (moved.isEmpty() || moved.size() != selected.size() || firstRow < 0 || firstRow > remaining.size())
        return false;

    auto reordered = remaining.first(firstRow) + moved + remaining.sliced(firstRow);
    if (reordered == m_draft.order())
        return false;
    resetOrder(std::move(reordered), moved);
    return true;
}

Qt::DropActions PageOrderListModel::supportedDropActions() const
{
    return Qt::MoveAction;
}

void PageOrderListModel::resetOrder(QVector<int> order, QVector<int> selection, QVector<int> undoSelection)
{
    if (order == m_draft.order()) {
        return;
    }

    beginResetModel();
    m_orderId = QUuid::createUuid();
    m_lastMovedSourceIndexes = std::move(selection);
    const auto before = m_draft.state();
    m_draft.setOrder(std::move(order));
    endResetModel();
    rememberChange(before, undoSelection.isEmpty() ? m_lastMovedSourceIndexes : undoSelection);
}
