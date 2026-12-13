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
    if (const auto checked = tasks.preview(snapshot.taskId, output.changes); !checked)
        return std::unexpected(checked.error());
    QHash<QUuid, QString> names;
    QHash<QUuid, QPair<int, const labelqt::core::Label*>> labels;
    QHash<QUuid, QUuid> allowed;
    for (const auto& label : snapshot.labels)
        if (!label.deleted)
            allowed.insert(label.id, label.pageId);
    for (const auto& page : project.images()) {
        names.insert(page.id, page.name);
        int ordinal = 0;
        for (const auto& label : page.labels) {
            if (label.isDeleted())
                continue;
            ++ordinal;
            if (allowed.contains(label.id()))
                labels.insert(label.id(), {ordinal, &label});
        }
    }

    AutomationReview review;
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
        row.candidate = change;
        if (change.groupId)
            row.targetGroup = project.groupName(*change.groupId);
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
