#include "ui/search/ProjectTextSearchModel.h"

ProjectTextSearchModel::ProjectTextSearchModel(QObject* parent) : QAbstractTableModel(parent) {}
void ProjectTextSearchModel::setResult(labelqt::services::ProjectTextSearchResult result, QSet<int> checked)
{
    beginResetModel();
    m_result = std::move(result);
    checked.removeIf([this](int row) { return row < 0 || row >= rowCount(); });
    m_checked = std::move(checked);
    endResetModel();
}
const labelqt::services::ProjectTextSearchResult& ProjectTextSearchModel::result() const
{
    return m_result;
}
int ProjectTextSearchModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_result.matches.size());
}
int ProjectTextSearchModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : 2;
}

Qt::ItemFlags ProjectTextSearchModel::flags(const QModelIndex& index) const
{
    auto result = QAbstractTableModel::flags(index);
    if (index.column() == CheckColumn)
        result |= Qt::ItemIsUserCheckable;
    return result;
}

bool ProjectTextSearchModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (!index.isValid() || !checkIndex(index) || index.column() != CheckColumn || role != Qt::CheckStateRole)
        return false;
    if (value.toInt() == Qt::Checked)
        m_checked.insert(index.row());
    else
        m_checked.remove(index.row());
    emit dataChanged(index, index, {role});
    return true;
}

void ProjectTextSearchModel::setAllChecked(bool checked)
{
    m_checked.clear();
    if (checked)
        for (int row = 0; row < rowCount(); ++row)
            m_checked.insert(row);
    if (rowCount())
        emit dataChanged(index(0, CheckColumn), index(rowCount() - 1, CheckColumn), {Qt::CheckStateRole});
}

QVariant ProjectTextSearchModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || !checkIndex(index))
        return {};
    const auto& match = m_result.matches.at(index.row());
    if (index.column() == CheckColumn)
        return role == Qt::CheckStateRole ? QVariant(m_checked.contains(index.row()) ? Qt::Checked : Qt::Unchecked)
                                          : QVariant{};
    switch (role) {
    case Qt::DisplayRole:
        return match.imageName;
    case Qt::AccessibleTextRole:
    case Qt::ToolTipRole:
        return QStringLiteral("%1 / %2\n%3").arg(match.imageName).arg(match.displayNumber).arg(match.text);
    default:
        return {};
    }
}
