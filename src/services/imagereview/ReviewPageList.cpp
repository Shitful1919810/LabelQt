#include "ReviewPageList.h"
#include <algorithm>

namespace labelqt::services {
int ReviewPageList::visibleRow(int source) const
{
    const auto it = std::ranges::lower_bound(m_entries, source, {}, &Entry::sourceRow);
    return it == m_entries.end() || it->sourceRow != source ? -1 : static_cast<int>(it - m_entries.begin());
}

int ReviewPageList::adjacent(int source, int direction) const
{
    const auto it = std::ranges::lower_bound(m_entries, source + (direction > 0), {}, &Entry::sourceRow);
    if (direction < 0)
        return it == m_entries.begin() ? -1 : std::prev(it)->sourceRow;
    return it == m_entries.end() ? -1 : it->sourceRow;
}

int ReviewPageList::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_entries.size());
}

QVariant ReviewPageList::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount() || index.column() != 0)
        return {};
    const auto& entry = m_entries.at(index.row());
    switch (role) {
    case Qt::DisplayRole:
        return entry.name;
    case Qt::AccessibleTextRole:
    case Qt::ToolTipRole:
        return entry.description;
    case SourceRow:
        return entry.sourceRow;
    case Paired:
        return entry.paired;
    case Unreadable:
        return entry.unreadable;
    default:
        return {};
    }
}

QHash<int, QByteArray> ReviewPageList::roleNames() const
{
    return {{Qt::DisplayRole, "pageName"},
            {Qt::ToolTipRole, "description"},
            {Paired, "paired"},
            {SourceRow, "sourceRow"},
            {Unreadable, "unreadable"}};
}

void ReviewPageList::replace(QList<Entry> entries)
{
    if (entries.size() == m_entries.size()) {
        m_entries = std::move(entries);
        if (!m_entries.isEmpty())
            emit dataChanged(index(0, 0), index(rowCount() - 1, 0));
        return;
    }
    beginResetModel();
    m_entries = std::move(entries);
    endResetModel();
}
} // namespace labelqt::services
