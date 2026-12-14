#include "ReviewPageList.h"

namespace labelqt::services {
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
