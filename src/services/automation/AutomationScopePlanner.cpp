#include "services/automation/AutomationScopePlanner.h"

namespace labelqt::services::AutomationScopePlanner {
bool matches(const labelqt::core::Project& project, const labelqt::core::Label& label,
             const ProjectTaskRequest& request)
{
    if (!request.targetGroups)
        return true;
    return !label.isDeleted() && request.targetGroups->contains(project.groupId(label.group()));
}

std::expected<ProjectTaskRequest, TaskError> plan(const AutomationTaskSpec& spec, const labelqt::core::Project& project,
                                                  int currentPage, const QVector<int>& selectedLabels,
                                                  const std::optional<AutomationTargets>& targets)
{
    ProjectTaskRequest request;
    request.readFields = spec.readFields;
    request.writeFields = spec.writeFields;
    request.structureAccess = spec.structureAccess;
    request.allowCreate = spec.allowCreate;
    request.readPageOrder = spec.pageOrder;
    request.readGroups = spec.groups;
    request.readMetadata = spec.metadata;
    const auto scope = targets ? targets->scope : spec.scope;
    if (targets) {
        if (targets->groups.isEmpty() || (spec.allowCreate && scope == AutomationScope::SelectedLabels))
            return std::unexpected(TaskError::InvalidScope);
        for (auto id : targets->groups)
            if (project.groupName(id).isEmpty())
                return std::unexpected(TaskError::InvalidScope);
        request.targetGroups = targets->groups;
        request.readPageOrder = true;
    }
    if (scope == AutomationScope::PageRange) {
        if (!targets || targets->firstPage < 0 || targets->firstPage > targets->lastPage ||
            targets->lastPage >= project.images().size())
            return std::unexpected(TaskError::InvalidScope);
        for (int i = targets->firstPage; i <= targets->lastPage; ++i)
            request.pages.insert(project.images().at(i).id);
    }
    else if (scope == AutomationScope::Project) {
        for (const auto& page : project.images())
            request.pages.insert(page.id);
    }
    else {
        if (currentPage < 0 || currentPage >= project.images().size())
            return std::unexpected(TaskError::InvalidScope);
        const auto& page = project.images().at(currentPage);
        if (scope == AutomationScope::CurrentPage)
            request.pages.insert(page.id);
        else {
            for (int index : selectedLabels) {
                if (index < 0 || index >= page.labels.size() || page.labels.at(index).isDeleted())
                    return std::unexpected(TaskError::InvalidScope);
                if (matches(project, page.labels.at(index), request))
                    request.labels.insert(page.labels.at(index).id());
            }
        }
    }
    if (request.pages.isEmpty() && request.labels.isEmpty())
        return std::unexpected(TaskError::InvalidScope);
    if (!request.writeFields.isEmpty() || request.allowCreate ||
        request.structureAccess.contains(StructureAction::OrderLabels)) {
        request.writePages = request.pages;
        request.writeLabels = request.labels;
    }
    return request;
}
} // namespace labelqt::services::AutomationScopePlanner
