#pragma once
#include "ReviewPreviewLoader.h"
#include "services/imagereview/ReviewPairingDraft.h"
#include <QAbstractTableModel>
#include <QCache>
#include <QTableView>

namespace pairingui {
using Draft = labelqt::services::ReviewPairingDraft;
class Pages final : public QAbstractTableModel {
public:
    enum Mode { Pairs, Originals, Results };
    Pages(Draft& draft, Mode mode, QWidget* parent);
    void showRows(QList<int> indexes);
    int sourceRow(int row) const
    {
        return m_indexes.value(row, -1);
    }
    int position(int index) const
    {
        return static_cast<int>(m_indexes.indexOf(index));
    }
    int rowCount(const QModelIndex& parent = {}) const override;
    int columnCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role) const override;
    QVariant headerData(int section, Qt::Orientation orientation, int role) const override;
    Qt::ItemFlags flags(const QModelIndex& index) const override;
    bool thumbnails{true};

private:
    QPixmap thumbnail(bool original, int page) const;
    Draft& m_draft;
    Mode m_mode;
    QList<int> m_indexes;
    mutable ReviewPreviewLoader m_loader;
    mutable QCache<int, QPixmap> m_cache{128};
    mutable bool m_busy{};
    QIcon m_link, m_fixed, m_warning;
};

class Table final : public QTableView {
public:
    Table(Pages& pages, QWidget* parent);
    std::function<void(int, int)> moveResult;

protected:
    void startDrag(Qt::DropActions) override;
    void dragEnterEvent(QDragEnterEvent*) override;
    void dragMoveEvent(QDragMoveEvent*) override;
    void dropEvent(QDropEvent*) override;

private:
    Pages& m_pages;
    int m_from{-1};
};
} // namespace pairingui
