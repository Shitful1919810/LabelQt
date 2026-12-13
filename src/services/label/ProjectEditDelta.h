#pragma once

#include "core/Project.h"
#include "services/label/ProjectEditPlan.h"
#include <expected>

namespace labelqt::services {

// Prepared only against the live owner-thread document. Keep deltas, not a document snapshot, in history.
class ProjectEditDelta {
public:
    static std::expected<ProjectEditDelta, LabelCommitError> prepare(const core::Project& project,
                                                                     const ProjectEditPlan& plan);
    bool apply(core::Project& project, bool forward) const;
    bool empty() const
    {
        return !m_groups && m_pages.isEmpty();
    }
    LabelCommitReceipt receipt;

private:
    struct Catalog {
        QStringList names;
        QHash<QString, QUuid> ids;
    };
    struct Fields {
        std::optional<QString> text;
        std::optional<QString> group;
        std::optional<QPointF> position;
        std::optional<bool> deleted;
    };
    struct Page {
        QHash<QUuid, QPair<Fields, Fields>> edits;
        QVector<core::Label> additions;
        QVector<QUuid> beforeOrder;
        QVector<QUuid> afterOrder;
    };
    std::optional<QPair<Catalog, Catalog>> m_groups;
    QHash<QUuid, Page> m_pages;
};
} // namespace labelqt::services
