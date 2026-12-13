#pragma once

#include "services/label/LabelChange.h"
#include <QHash>

namespace labelqt::services {

struct GroupCreation {
    QUuid ref;
    QString name;
};

struct ProjectStructure {
    QVector<GroupCreation> created;
    QHash<QUuid, QString> renamed;
    QHash<QUuid, QUuid> removed;
    QVector<QUuid> groupOrder;
    QHash<QUuid, QVector<QUuid>> labelOrders;

    bool changesGroups() const
    {
        return !created.isEmpty() || global();
    }
    bool global() const
    {
        return !renamed.isEmpty() || !removed.isEmpty() || !groupOrder.isEmpty();
    }
    bool empty() const
    {
        return !changesGroups() && labelOrders.isEmpty();
    }
};

struct ProjectEditPlan {
    QVector<LabelChange> changes;
    ProjectStructure structure;
};
} // namespace labelqt::services
