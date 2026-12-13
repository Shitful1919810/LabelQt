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

struct StructureImpact {
    QHash<QUuid,QString> originalGroups;
    QHash<QUuid,QString> finalGroups;
    QStringList affectedPages;
    int outsideTargets{0};
    int affectedLabels{0};
    QVector<QPair<QString,QStringList>> orders;
};

class AutomationReview final {
public:
    static std::expected<AutomationReview, TaskError> prepare(ProjectTaskService& tasks,
                                                              const labelqt::core::Project& project,
                                                              const ProjectTaskSnapshot& snapshot,
                                                              const AutomationTaskResult& output);
    QUuid taskId;
    QUuid sessionId;
    ProjectStructure structure;
    StructureImpact impact;
    QVector<AutomationReviewRow> rows;
    qsizetype candidateCount{0};
    std::optional<QPair<int, int>> locate(const labelqt::core::Project& project, int row) const;
};
} // namespace labelqt::services
