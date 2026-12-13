#include "services/automation/AutomationReview.h"

namespace labelqt::services {

std::expected<AutomationReview, TaskError> AutomationReview::prepare(ProjectTaskService& tasks,
                                                                     const labelqt::core::Project& project,
                                                                     const ProjectTaskSnapshot& snapshot,
                                                                     const AutomationTaskResult& output)
{
    if (snapshot.taskId != output.taskId || snapshot.sessionId != output.sessionId)
        return std::unexpected(TaskError::StaleSession);
    // Validate the entire proposal before allowing the user to select a subset.
    if (const auto checked = tasks.preview(snapshot.taskId, output.changes, output.structure); !checked)
        return std::unexpected(checked.error());
    QHash<QUuid, QString> names;
    QHash<QUuid, QPair<int, const labelqt::core::Label*>> labels;
    QHash<QUuid, QUuid> allowed;
    for (const auto& label : snapshot.labels)
        if (!label.deleted)
            allowed.insert(label.id, label.pageId);
    AutomationReview review;
    review.structure = output.structure;
    const auto& structure = review.structure;
    auto& impact = review.impact;
    for (const auto& name : project.groups()) {
        const auto id = project.groupId(name);
        impact.originalGroups.insert(id, name);
        if (!structure.removed.contains(id))
            impact.finalGroups.insert(id, structure.renamed.value(id, name));
    }
    for (const auto& group : structure.created)
        impact.finalGroups.insert(group.ref, group.name);
    QHash<QUuid, int> additions;
    for (const auto& change : output.changes)
        if (!change.creationRef.isNull())
            additions.insert(change.creationRef, static_cast<int>(additions.size()) + 1);
    for (const auto& page : project.images()) {
        names.insert(page.id, page.name);
        int ordinal = 0;
        const int previous = impact.affectedLabels;
        for (const auto& label : page.labels) {
            if (structure.global()) {
                const auto group = project.groupId(label.group());
                if (structure.removed.contains(group) || structure.renamed.contains(group) ||
                    !structure.groupOrder.isEmpty()) {
                    ++impact.affectedLabels;
                    if (!allowed.contains(label.id()))
                        ++impact.outsideTargets;
                }
            }
            if (label.isDeleted())
                continue;
            ++ordinal;
            if (allowed.contains(label.id()))
                labels.insert(label.id(), {ordinal, &label});
        }
        if (previous != impact.affectedLabels)
            impact.affectedPages.append(page.name);
        if (const auto it = structure.labelOrders.constFind(page.id); it != structure.labelOrders.cend()) {
            QStringList order;
            for (auto id : *it)
                order.append(additions.contains(id) ? QStringLiteral("+%1").arg(additions.value(id))
                                                    : QString::number(labels.value(id).first));
            impact.orders.append({page.name, order});
        }
    }

    if (!structure.empty())
        review.rows.append(AutomationReviewRow{}); // A single plan header, followed by its label details.
    review.taskId = snapshot.taskId;
    review.sessionId = snapshot.sessionId;
    const auto rowFor = [&](QUuid pageId, QUuid labelId) {
        AutomationReviewRow row;
        row.pageId = pageId;
        row.pageName = names.value(pageId);
        row.labelId = labelId;
        if (const auto it = labels.constFind(labelId); it != labels.cend()) {
            row.ordinal = it->first;
            row.before = *it->second;
        }
        return row;
    };
    for (const auto& change : output.changes) {
        auto row = rowFor(change.pageId, change.labelId);
        if (!change.labelId.isNull() && !row.before)
            return std::unexpected(TaskError::NotAllowed);
        if (!change.creationRef.isNull())
            row.ordinal = -additions.value(change.creationRef);
        row.candidate = change;
        if (change.groupId)
            row.targetGroup = impact.finalGroups.value(*change.groupId);
        review.rows.append(std::move(row));
    }
    review.candidateCount = review.rows.size();
    for (const auto& diagnostic : output.diagnostics) {
        auto row = rowFor(diagnostic.pageId, diagnostic.labelId);
        if (!row.before || allowed.value(diagnostic.labelId) != diagnostic.pageId)
            return std::unexpected(TaskError::NotAllowed);
        row.diagnostic = diagnostic;
        review.rows.append(std::move(row));
    }
    return review;
}

std::optional<QPair<int, int>> AutomationReview::locate(const labelqt::core::Project& project, int row) const
{
    if (row < 0 || row >= rows.size())
        return {};
    const auto& target = rows.at(row);
    for (int i = 0; i < project.images().size(); ++i) {
        const auto& page = project.images().at(i);
        if (page.id != target.pageId)
            continue;
        for (int j = 0; j < page.labels.size(); ++j)
            if (page.labels.at(j).id() == target.labelId && !page.labels.at(j).isDeleted())
                return QPair{i, j};
    }
    return {};
}
} // namespace labelqt::services
