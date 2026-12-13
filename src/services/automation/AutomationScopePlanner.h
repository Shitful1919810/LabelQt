#pragma once

#include "services/automation/ProjectTaskService.h"

namespace labelqt::services {

enum class AutomationScope { SelectedLabels, CurrentPage, PageRange, Project };

struct AutomationTaskSpec {
    AutomationScope scope{AutomationScope::SelectedLabels};
    QSet<ProjectField> readFields;
    QSet<ProjectField> writeFields;
    QSet<StructureAction> structureAccess;
    bool allowCreate{false};
    bool pageOrder{false};
    bool groups{false};
    bool metadata{false};
};

struct AutomationTargets {
    AutomationScope scope{AutomationScope::SelectedLabels};
    int firstPage{0};
    int lastPage{0};
    QSet<QUuid> groups;
};

namespace AutomationScopePlanner {
std::expected<ProjectTaskRequest, TaskError> plan(const AutomationTaskSpec& spec, const labelqt::core::Project& project,
                                                  int currentPage, const QVector<int>& selectedLabels,
                                                  const std::optional<AutomationTargets>& targets = {});
bool matches(const labelqt::core::Project& project, const labelqt::core::Label& label,
             const ProjectTaskRequest& request);
} // namespace AutomationScopePlanner
} // namespace labelqt::services
