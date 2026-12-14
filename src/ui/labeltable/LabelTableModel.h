#pragma once

#include "core/AppPreferences.h"
#include "core/Label.h"
#include "ui/labeltable/CurrentPageLabelContext.h"

#include <QAbstractTableModel>
#include <QColor>
#include <QStringList>
#include <QVector>

class QMimeData;

class LabelTableModel final : public QAbstractTableModel {
    Q_OBJECT

public:
    enum { MarkerStyleRole = Qt::UserRole + 1 };
    enum Column {
        NumberColumn = 0,
        TextColumn = 1,
        GroupColumn = 2,
        ColumnCount = 3,
    };

    explicit LabelTableModel(QObject* parent = nullptr);

    void setLabelsProvider(CurrentPageLabelContext::LabelsProvider provider);
    void setGroupFilter(QStringList groupFilter);
    void setGroups(QStringList groups, QVector<labelqt::core::LabelGroupStyle> groupStyles);
    void refresh();
    void labelChanged(int row);
    void groupChanged(int sourceIndex);
    void setCommentStates(QHash<QUuid, bool> resolvedByLabel);
    int sourceIndexForRow(int row) const;
    int rowForSourceIndex(int sourceIndex) const;
    const CurrentPageLabelContext& labelContext() const noexcept;

    int rowCount(const QModelIndex& parent = QModelIndex()) const override;
    int columnCount(const QModelIndex& parent = QModelIndex()) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    bool setData(const QModelIndex& index, const QVariant& value, int role = Qt::EditRole) override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role = Qt::DisplayRole) const override;
    Qt::DropActions supportedDragActions() const override;
    Qt::DropActions supportedDropActions() const override;
    QStringList mimeTypes() const override;
    QMimeData* mimeData(const QModelIndexList& indexes) const override;
    bool canDropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                         const QModelIndex& parent) const override;
    bool dropMimeData(const QMimeData* data, Qt::DropAction action, int row, int column,
                      const QModelIndex& parent) override;

signals:
    void labelEditRequested(int sourceIndex, int column, QVariant newValue);
    void labelsReorderRequested(QVector<int> sourceIndexes, int visibleDropRow);

private:
    QColor colorForGroup(const QString& group) const;

    CurrentPageLabelContext m_labelContext;
    QStringList m_groups;
    QVector<labelqt::core::LabelGroupStyle> m_groupStyles;
    QHash<QUuid, bool> m_commentStates;
};
