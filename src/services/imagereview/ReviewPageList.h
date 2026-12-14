#pragma once

#include <QAbstractListModel>

namespace labelqt::services {

// A read-only projection of the mapping. Pairing is not a proofreading verdict.
class ReviewPageList final : public QAbstractListModel {
public:
    struct Entry {
        QString name;
        QString description;
        bool paired;
        bool unreadable;
        int sourceRow;
    };
    enum Role { Paired = Qt::UserRole + 1, Unreadable, SourceRow };
    int visibleRow(int source) const;
    int adjacent(int source, int direction) const;
    int rowCount(const QModelIndex& parent = {}) const override;
    QVariant data(const QModelIndex& index, int role = Qt::DisplayRole) const override;
    QHash<int, QByteArray> roleNames() const override;

private:
    friend class ImageReviewSession;
    void replace(QList<Entry> entries);
    QList<Entry> m_entries;
};

} // namespace labelqt::services
