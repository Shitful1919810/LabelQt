#pragma once

#include "services/automation/AutomationProtocol.h"

namespace labelqt::services {

struct AutomationReviewRow {
    QUuid pageId;
    QUuid labelId;
    QString pageName;
    int ordinal{0};
    std::optional<labelqt::core::Label> before;
    std::optional<LabelChange> candidate;
    std::optional<AutomationDiagnostic> diagnostic;
    QString targetGroup;
};

class AutomationReview final {
public:
    static std::expected<AutomationReview, TaskError> prepare(ProjectTaskService& tasks,
                                                              const labelqt::core::Project& project,
                                                              const ProjectTaskSnapshot& snapshot,
                                                              const AutomationTaskResult& output);
    QUuid taskId;
    QUuid sessionId;
    QVector<AutomationReviewRow> rows;
    qsizetype candidateCount{0};
    std::optional<QPair<int, int>> locate(const labelqt::core::Project& project, int row) const;
};
} // namespace labelqt::services
