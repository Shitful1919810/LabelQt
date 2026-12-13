#pragma once

#include "services/io/FileRevision.h"
#include "services/label/ProjectEditPlan.h"
#include "services/project/ProjectRevisionTracker.h"
#include <QObject>
#include <QPointer>
#include <QSet>
#include <chrono>
#include <expected>

namespace labelqt::services {
class ProjectController;
class LabelEditController;

enum class TaskError {
    WrongThread,
    InvalidScope,
    InvalidIdentity,
    UnknownTask,
    StaleSession,
    Conflict,
    NotAllowed,
    InvalidChange,
    LimitExceeded
};

enum class StructureAction { CreateGroup, RenameGroup, RemoveGroup, OrderGroups, OrderLabels };

inline bool hasGroupAccess(const QSet<StructureAction>& access)
{
    return access.contains(StructureAction::CreateGroup) || access.contains(StructureAction::RenameGroup) ||
           access.contains(StructureAction::RemoveGroup) || access.contains(StructureAction::OrderGroups);
}

struct ProjectTaskRequest {
    QSet<QUuid> pages;
    QSet<QUuid> labels;
    QSet<QUuid> writePages;
    QSet<QUuid> writeLabels;
    QSet<ProjectField> readFields{ProjectField::Text};
    QSet<ProjectField> writeFields;
    // Absent for legacy capture; an empty filter is never interpreted as "all".
    std::optional<QSet<QUuid>> targetGroups;
    QSet<StructureAction> structureAccess;
    bool allowCreate{false};
    bool readPageOrder{false};
    bool readGroups{false};
    bool readMetadata{false};
};

struct TaskLabelSnapshot {
    QUuid pageId;
    QUuid id;
    std::optional<QString> text;
    std::optional<QPointF> position;
    std::optional<QUuid> groupId;
    bool deleted{false};
};

struct TaskImageSource {
    QString name;
    QString path;
};

struct ProjectTaskSnapshot {
    QUuid taskId;
    QUuid sessionId;
    QUuid projectId;
    quint64 revision{0};
    QVector<TaskLabelSnapshot> labels;
    QVector<QUuid> pages;
    QHash<QUuid, QString> groups;
    QVector<QUuid> groupOrder;
    QVector<QUuid> targetGroups;
    QHash<QUuid, TaskImageSource> imageSources;
    QStringList metadata;
};

struct ProjectTaskCommitReceipt {
    QUuid taskId;
    QUuid sessionId;
    quint64 revision{0};
    LabelCommitReceipt labels;
};

// Host-thread gateway. Workers receive snapshots by value and queue submit() onto this QObject's thread.
// Scope and dependencies are retained by the host, never trusted from an echoed worker snapshot.
class ProjectTaskService final : public QObject {
public:
    ProjectTaskService(ProjectController& project, LabelEditController& editor, QObject* parent = nullptr);
    std::expected<ProjectTaskSnapshot, TaskError> capture(const ProjectTaskRequest& request);
    std::expected<void, TaskError> preview(QUuid taskId, const QVector<LabelChange>& changes,
                                           const ProjectStructure& structure = {}) const;
    bool sameSession(QUuid session) const;
    bool diskMatches() const;
    std::expected<ProjectTaskCommitReceipt, TaskError> submit(QUuid taskId, QVector<LabelChange> changes,
                                                              const QString& commandText,
                                                              const ProjectStructure& structure = {},
                                                              bool globalConfirmed = false);
    std::expected<void, TaskError> cancel(QUuid taskId);

private:
    struct Task {
        QUuid session;
        ProjectTaskRequest request;
        QHash<QUuid, QUuid> labels;
        QHash<ProjectResource, quint64> dependencies;
        std::chrono::steady_clock::time_point started;
        QHash<QString, FileRevision> assets;
        QHash<QUuid, quint64> groupVersions;
    };
    void prune();
    std::expected<void, TaskError> validate(const Task& task, const QVector<LabelChange>& changes,
                                            const ProjectStructure& structure) const;
    QPointer<ProjectController> m_project;
    QPointer<LabelEditController> m_editor;
    QHash<QUuid, Task> m_tasks;
};
} // namespace labelqt::services
