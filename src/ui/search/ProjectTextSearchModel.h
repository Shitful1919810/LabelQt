#pragma once
#include "services/label/ProjectTextSearchService.h"
#include <QAbstractTableModel>

class ProjectTextSearchModel final : public QAbstractTableModel {
public:
    enum { MatchColumn, CheckColumn };
    explicit ProjectTextSearchModel(QObject* parent = nullptr);
    void setResult(labelqt::services::ProjectTextSearchResult result, QSet<int> checked = {});
    const labelqt::services::ProjectTextSearchResult& result() const;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role) override;
    void setAllChecked(bool checked);
    const QSet<int>& checkedRows() const
    {
        return m_checked;
    }
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;

private:
    labelqt::services::ProjectTextSearchResult m_result;
    QSet<int> m_checked;
};
