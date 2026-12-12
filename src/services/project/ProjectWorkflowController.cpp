#include "services/project/ProjectWorkflowController.h"
#include "services/project/DocumentSessionGuard.h"

#include "services/project/ProjectImageRenameService.h"
#include "services/project/ProjectLocationService.h"
#include "services/project/ProjectPageOrderService.h"

#include <utility>

namespace labelqt::services {

ProjectWorkflowController::ProjectWorkflowController(ProjectController& controller, labelqt::core::UndoStack& undoStack,
                                                     QString reorderPagesText)
    : m_controller(controller), m_project(controller.project()), m_undoStack(undoStack),
      m_reorderPagesText(std::move(reorderPagesText))
{
}

void ProjectWorkflowController::setCallbacks(ReplaceImagesCallback replaceImages, DirtyCallback dirty)
{
    m_replaceImages = std::move(replaceImages);
    m_dirty = std::move(dirty);
}

ProjectMergePlan ProjectWorkflowController::createMergePlan(const QStringList& paths) const
{
    return ProjectMergeService::createPlan(paths);
}

labelqt::core::Project ProjectWorkflowController::mergedProject(ProjectMergePlan mergePlan,
                                                                const QVector<int>& selectedCandidateIndexes,
                                                                const QString& savePath,
                                                                const QVector<int>& pageOrder) const
{
    return ProjectMergeService::mergedProjectWithSelections(std::move(mergePlan), selectedCandidateIndexes, savePath,
                                                            pageOrder);
}

labelqt::core::Project
ProjectWorkflowController::mergedProjectPreview(const ProjectMergePlan& mergePlan,
                                                const QVector<int>& selectedCandidateIndexes) const
{
    return ProjectMergeService::mergedProjectWithSelections(mergePlan, selectedCandidateIndexes);
}

void ProjectWorkflowController::saveProject(const labelqt::core::Project& project, const QString& path) const
{
    ProjectFileTransaction transaction(path);
    const auto expected = FileRevision::read(path);
    if (!expected)
        throw std::runtime_error(expected.error().toStdString());
    const auto output = ProjectLocationService::forOutput(project, path);
    (void)transaction.writeProject(output, *expected);
}

bool ProjectWorkflowController::applyPageOrder(const QVector<int>& order, const ProjectViewState& viewState)
{
    if (!ProjectPageOrderService::isValidOrder(order, static_cast<int>(m_project.images().size())) ||
        (order.size() == m_project.images().size() && ProjectPageOrderService::isIdentityOrder(order))) {
        return false;
    }

    const QVector<labelqt::core::ImageEntry> oldImages = m_project.images();
    const QStringList oldCommentLines = m_project.commentLines();
    const QString metadataPath = m_project.filePath();

    labelqt::core::Project reorderedProject = m_project;
    ProjectPageOrderService::reorderImages(reorderedProject, order);
    const QVector<labelqt::core::ImageEntry> newImages = reorderedProject.images();
    const QStringList newCommentLines = reorderedProject.commentLines();

    const DocumentSessionGuard session(m_controller);
    const auto apply = [self = QPointer<ProjectWorkflowController>(this), session, metadataPath,
                        viewState](const auto& images, const QStringList& comments) {
        if (!self || !session.current())
            return;
        if (self->m_replaceImages) {
            self->m_replaceImages(
                images, viewState.currentImageName, viewState.fallbackImageIndex, viewState.zoomPercent,
                viewState.normalizedCenter,
                ProjectLocationService::rebaseComments(comments, metadataPath, self->m_project.filePath()));
        }
        if (self && session.current() && self->m_dirty)
            self->m_dirty();
    };
    const QPointer<ProjectWorkflowController> guard(this);
    apply(newImages, newCommentLines);
    if (!guard || !session.current())
        return false;
    m_undoStack.push(
        m_reorderPagesText, m_reorderPagesText, m_reorderPagesText,
        [apply, oldImages, oldCommentLines] { apply(oldImages, oldCommentLines); },
        [apply, newImages, newCommentLines] { apply(newImages, newCommentLines); });
    return true;
}

std::expected<void, QString> ProjectWorkflowController::applyImageRename(const ProjectImageRenamePlan& plan)
{
    const std::expected<void, QString> result = m_controller.renameImages(plan);
    if (!result) {
        return result;
    }

    m_undoStack.clear();
    return {};
}

} // namespace labelqt::services
