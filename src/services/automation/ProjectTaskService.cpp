#include "services/automation/ProjectTaskService.h"

#include "core/ProjectIdentityService.h"
#include "services/automation/AutomationScopePlanner.h"
#include "services/label/LabelEditController.h"
#include "services/project/ProjectController.h"
#include <QThread>
#include <algorithm>
#include <utility>

namespace labelqt::services {
namespace {
bool labelField(ProjectField field)
{
    return field == ProjectField::Text || field == ProjectField::Position || field == ProjectField::Group ||
           field == ProjectField::Deleted;
}
} // namespace

ProjectTaskService::ProjectTaskService(ProjectController& project, LabelEditController& editor, QObject* parent)
    : QObject(parent), m_project(&project), m_editor(&editor)
{
}

void ProjectTaskService::prune()
{
    const auto session = m_project->revisions().session();
    const auto now = std::chrono::steady_clock::now();
    m_tasks.removeIf([&](const auto& entry) {
        return entry.value().session != session || now - entry.value().started > std::chrono::minutes(30);
    });
}

std::expected<ProjectTaskSnapshot, TaskError> ProjectTaskService::capture(const ProjectTaskRequest& request)
{
    if (QThread::currentThread() != thread() || (m_project && !m_project->isOwnerThread()))
        return std::unexpected(TaskError::WrongThread);
    if (!m_project || !m_editor || !m_editor->belongsTo(*m_project))
        return std::unexpected(TaskError::InvalidScope);
    prune();
    if (m_tasks.size() >= 64)
        return std::unexpected(TaskError::LimitExceeded);
    const auto& project = std::as_const(*m_project).project();
    if (!labelqt::core::ProjectIdentityService::valid(project))
        return std::unexpected(TaskError::InvalidIdentity);
    for (auto field : request.writeFields)
        if (!labelField(field))
            return std::unexpected(TaskError::InvalidScope);
    for (auto field : request.readFields)
        if (!labelField(field) && field != ProjectField::ImageSource && field != ProjectField::GroupMembers)
            return std::unexpected(TaskError::InvalidScope);
    if (request.pages.isEmpty() && request.labels.isEmpty())
        return std::unexpected(TaskError::InvalidScope);
    if (!request.pages.contains(request.writePages) || (request.allowCreate && request.writePages.isEmpty()))
        return std::unexpected(TaskError::InvalidScope);

    if (request.targetGroups && request.targetGroups->isEmpty())
        return std::unexpected(TaskError::InvalidScope);

    const auto& revisions = m_project->revisions();
    Task task{revisions.session(), request, {}, {}, std::chrono::steady_clock::now(), {}, {}};
    const auto depend = [&](QUuid id, ProjectField field) {
        task.dependencies.insert({id, field}, revisions.version({id, field}));
    };
    ProjectTaskSnapshot snapshot;
    snapshot.taskId = QUuid::createUuid();
    snapshot.sessionId = task.session;
    snapshot.projectId = project.id();
    snapshot.revision = revisions.revision();
    // A blind write must still conflict with a concurrent edit, without disclosing the old value.
    auto dependencies = request.readFields | request.writeFields;
    // Deletion affects the entire label even if the command cannot read its fields.
    if (request.writeFields.contains(ProjectField::Deleted))
        dependencies.unite({ProjectField::Text, ProjectField::Position, ProjectField::Group});
    if (request.targetGroups)
        depend(project.id(), ProjectField::Groups);
    QSet<QUuid> foundPages;
    QSet<QUuid> foundLabels;
    for (const auto& page : project.images()) {
        if (!request.pages.contains(page.id) && request.labels.isEmpty())
            continue;
        bool included = request.pages.contains(page.id);
        if (included)
            foundPages.insert(page.id);
        for (const auto& label : page.labels) {
            if (!request.pages.contains(page.id) && !request.labels.contains(label.id()))
                continue;
            included = true;
            foundLabels.insert(label.id());
            depend(label.id(), ProjectField::Exists);
            depend(label.id(), ProjectField::Deleted);
            if (request.targetGroups)
                depend(label.id(), ProjectField::Group);
            if (!AutomationScopePlanner::matches(project, label, request))
                continue;
            task.labels.insert(label.id(), page.id);
            TaskLabelSnapshot value{page.id, label.id(), {}, {}, {}, label.isDeleted()};
            for (const auto field : dependencies)
                if (labelField(field))
                    depend(label.id(), field);
            if (request.readFields.contains(ProjectField::Text))
                value.text = label.text();
            if (request.readFields.contains(ProjectField::Position))
                value.position = label.position();
            if (request.readFields.contains(ProjectField::Group))
                value.groupId = project.groupId(label.group());
            snapshot.labels.append(std::move(value));
        }
        if (included) {
            if (request.pages.contains(page.id) || request.targetGroups)
                depend(page.id, ProjectField::PageLabels);
            snapshot.pages.append(page.id);
            depend(page.id, ProjectField::Exists);
            if (request.readFields.contains(ProjectField::ImageSource)) {
                depend(page.id, ProjectField::ImageSource);
                snapshot.imageSources.insert(page.id, {page.name, page.path});
                const auto asset = FileRevision::read(page.path);
                if (!asset)
                    return std::unexpected(TaskError::InvalidScope);
                task.assets.insert(page.path, *asset);
            }
        }
    }
    if (foundPages != request.pages || !foundLabels.contains(request.labels) ||
        !foundLabels.contains(request.writeLabels))
        return std::unexpected(TaskError::InvalidScope);
    if (request.targetGroups && snapshot.labels.isEmpty() && !request.allowCreate &&
        !hasGroupAccess(request.structureAccess))
        return std::unexpected(TaskError::InvalidScope);
    if (request.readPageOrder)
        depend(project.id(), ProjectField::PageOrder);
    const bool includeGroups = hasGroupAccess(request.structureAccess) || request.readGroups || request.allowCreate ||
                               request.readFields.contains(ProjectField::Group) ||
                               request.readFields.contains(ProjectField::GroupMembers);
    if (includeGroups || request.writeFields.contains(ProjectField::Group)) {
        depend(project.id(), ProjectField::Groups);
        for (const auto& group : project.groups()) {
            const auto id = project.groupId(group);
            if (includeGroups) {
                snapshot.groups.insert(id, group);
                snapshot.groupOrder.append(id);
                if (request.targetGroups && request.targetGroups->contains(id))
                    snapshot.targetGroups.append(id);
            }
            depend(id, ProjectField::Exists);
            if (request.structureAccess.contains(StructureAction::RenameGroup) ||
                request.structureAccess.contains(StructureAction::RemoveGroup) ||
                request.structureAccess.contains(StructureAction::OrderGroups))
                task.groupVersions.insert(id, revisions.version({id, ProjectField::GroupMembers}));
            if (request.readFields.contains(ProjectField::GroupMembers))
                depend(id, ProjectField::GroupMembers);
        }
    }
    if (request.readMetadata) {
        depend(project.id(), ProjectField::Metadata);
        snapshot.metadata = project.commentLines();
    }
    if (!request.readPageOrder)
        std::sort(snapshot.pages.begin(), snapshot.pages.end());
    if (request.pages.isEmpty() && !request.targetGroups)
        std::ranges::sort(snapshot.labels, {}, &TaskLabelSnapshot::id);
    else if (!request.readPageOrder)
        std::ranges::stable_sort(snapshot.labels, {}, &TaskLabelSnapshot::pageId);
    m_tasks.insert(snapshot.taskId, std::move(task));
    return snapshot;
}

std::expected<void, TaskError> ProjectTaskService::cancel(QUuid taskId)
{
    if (QThread::currentThread() != thread() || (m_project && !m_project->isOwnerThread()))
        return std::unexpected(TaskError::WrongThread);
    if (!m_tasks.remove(taskId))
        return std::unexpected(TaskError::UnknownTask);
    return {};
}

bool ProjectTaskService::sameSession(QUuid session) const
{
    return m_project && m_project->isOwnerThread() && session == m_project->revisions().session();
}

bool ProjectTaskService::diskMatches() const
{
    if (!m_project || !m_project->isOwnerThread())
        return false;
    const auto& path = std::as_const(*m_project).project().filePath();
    if (path.isEmpty())
        return true;
    const auto disk = FileRevision::read(path);
    return disk && disk->sameContent(m_project->savedRevision());
}

std::expected<void, TaskError> ProjectTaskService::preview(QUuid taskId, const QVector<LabelChange>& changes,
                                                           const ProjectStructure& structure) const
{
    if (QThread::currentThread() != thread() || (m_project && !m_project->isOwnerThread()))
        return std::unexpected(TaskError::WrongThread);
    const auto it = m_tasks.constFind(taskId);
    if (it == m_tasks.cend())
        return std::unexpected(TaskError::UnknownTask);
    if (auto result = validate(it.value(), changes, structure); !result)
        return result;
    if (!m_editor->validatePlan({changes, structure}))
        return std::unexpected(TaskError::InvalidChange);
    return {};
}

std::expected<void, TaskError> ProjectTaskService::validate(const Task& task, const QVector<LabelChange>& changes,
                                                            const ProjectStructure& structure) const
{
    const auto project = m_project;
    if (!project || !m_editor)
        return std::unexpected(TaskError::StaleSession);
    const auto& revisions = project->revisions();
    if (task.session != revisions.session())
        return std::unexpected(TaskError::StaleSession);
    if (std::chrono::steady_clock::now() - task.started > std::chrono::minutes(30))
        return std::unexpected(TaskError::UnknownTask);
    for (auto dependency = task.dependencies.cbegin(); dependency != task.dependencies.cend(); ++dependency)
        if (!revisions.contains(dependency.key()) || revisions.version(dependency.key()) != dependency.value())
            return std::unexpected(TaskError::Conflict);
    for (auto asset = task.assets.cbegin(); asset != task.assets.cend(); ++asset) {
        const auto current = FileRevision::read(asset.key());
        if (!current || !current->sameContent(asset.value()))
            return std::unexpected(TaskError::Conflict);
    }
    if (changes.size() > 10000)
        return std::unexpected(TaskError::LimitExceeded);
    const auto& access = task.request.structureAccess;
    if ((!structure.created.isEmpty() && !access.contains(StructureAction::CreateGroup)) ||
        (!structure.renamed.isEmpty() && !access.contains(StructureAction::RenameGroup)) ||
        (!structure.removed.isEmpty() && !access.contains(StructureAction::RemoveGroup)) ||
        (!structure.groupOrder.isEmpty() && !access.contains(StructureAction::OrderGroups)) ||
        (!structure.labelOrders.isEmpty() && !access.contains(StructureAction::OrderLabels)))
        return std::unexpected(TaskError::NotAllowed);
    const auto impactedGroups = structure.groupOrder.isEmpty() ? structure.renamed.keys() + structure.removed.keys()
                                                               : task.groupVersions.keys();
    for (auto id : impactedGroups)
        if (!task.groupVersions.contains(id) ||
            task.groupVersions.value(id) != revisions.version({id, ProjectField::GroupMembers}))
            return std::unexpected(TaskError::Conflict);
    QSet<QUuid> newGroups;
    for (const auto& group : structure.created)
        newGroups.insert(group.ref);
    // Compare complete target sets on the host. A subset, cross-page ID or duplicate is not a permutation.
    QHash<QUuid, QSet<QUuid>> sortable;
    for (auto it = task.labels.cbegin(); !structure.labelOrders.isEmpty() && it != task.labels.cend(); ++it)
        if (structure.labelOrders.contains(it.value()) &&
            (task.request.writeLabels.contains(it.key()) || task.request.writePages.contains(it.value())))
            sortable[it.value()].insert(it.key());
    qsizetype textSize = 0;
    for (const auto& change : changes) {
        if (change.labelId.isNull()) {
            const auto group = change.groupId.value_or(QUuid{});
            if (structure.labelOrders.contains(change.pageId))
                sortable[change.pageId].insert(change.creationRef);
            if (!task.request.allowCreate || !task.request.writePages.contains(change.pageId) ||
                (task.request.targetGroups && !newGroups.contains(group) &&
                 !task.request.targetGroups->contains(group)))
                return std::unexpected(TaskError::NotAllowed);
        }
        else {
            if (change.deleted.value_or(false) && structure.labelOrders.contains(change.pageId))
                sortable[change.pageId].remove(change.labelId);
            if (task.labels.value(change.labelId) != change.pageId ||
                (!task.request.writeLabels.contains(change.labelId) &&
                 !task.request.writePages.contains(change.pageId)))
                return std::unexpected(TaskError::NotAllowed);
            if ((change.text && !task.request.writeFields.contains(ProjectField::Text)) ||
                (change.position && !task.request.writeFields.contains(ProjectField::Position)) ||
                (change.groupId && !task.request.writeFields.contains(ProjectField::Group)) ||
                (change.deleted && !task.request.writeFields.contains(ProjectField::Deleted)))
                return std::unexpected(TaskError::NotAllowed);
        }
        if (change.text)
            textSize += change.text->size();
        if (textSize > 4 * 1024 * 1024)
            return std::unexpected(TaskError::LimitExceeded);
    }
    for (auto it = structure.labelOrders.cbegin(); it != structure.labelOrders.cend(); ++it) {
        const auto expected = sortable.value(it.key());
        if (expected.isEmpty() || it->size() != expected.size() || expected != QSet<QUuid>(it->begin(), it->end()))
            return std::unexpected(TaskError::NotAllowed);
    }
    return {};
}

std::expected<ProjectTaskCommitReceipt, TaskError>
ProjectTaskService::submit(QUuid taskId, QVector<LabelChange> changes, const QString& commandText,
                           const ProjectStructure& structure, bool globalConfirmed)
{
    if (QThread::currentThread() != thread() || (m_project && !m_project->isOwnerThread()))
        return std::unexpected(TaskError::WrongThread);
    auto it = m_tasks.find(taskId);
    if (it == m_tasks.end())
        return std::unexpected(TaskError::UnknownTask);
    const Task task = it.value();
    // Consume before callbacks: a duplicate, canceled or reentrant delivery cannot apply a result twice.
    m_tasks.erase(it);
    const auto project = m_project;
    if (structure.global() && !globalConfirmed)
        return std::unexpected(TaskError::NotAllowed);
    if (const auto result = validate(task, changes, structure); !result)
        return std::unexpected(result.error());
    const auto committed = m_editor->commitPlan({std::move(changes), structure}, commandText);
    if (!committed)
        return std::unexpected(TaskError::InvalidChange);
    // Synchronous edit observers can replace the document or retire the task service.
    if (!project)
        return std::unexpected(TaskError::StaleSession);
    const auto& after = project->revisions();
    if (after.session() != task.session)
        return std::unexpected(TaskError::StaleSession);
    return ProjectTaskCommitReceipt{taskId, after.session(), after.revision(), *committed};
}
} // namespace labelqt::services
