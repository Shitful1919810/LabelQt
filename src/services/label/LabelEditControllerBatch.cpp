#include "services/label/LabelEditController.h"

#include "services/label/ProjectEditDelta.h"
#include <QCoreApplication>

namespace labelqt::services {
namespace {
core::Project beforeBatch(core::Project snapshot)
{
    // Keep references to live ImageEntry objects valid. Only the snapshot detaches its directory.
    snapshot.images().detach();
    return snapshot;
}
} // namespace
std::expected<bool, QString> LabelEditController::replaceTexts(const QByteArray& revision,
                                                               QVector<LabelTextReplacement> edits,
                                                               const QString& commandText)
{
    const auto stale = []() -> std::expected<bool, QString> {
        return std::unexpected(QCoreApplication::translate("LabelEditController",
                                                           "The project changed. Refresh the replacement preview."));
    };
    if (revision != ProjectTextSearchService::revision(m_project))
        return stale();
    QSet<QPair<int, int>> seen;
    for (const auto& edit : edits) {
        const auto* image = imageAt(edit.imageIndex);
        if (!image || edit.labelIndex < 0 || edit.labelIndex >= image->labels.size() ||
            image->labels.at(edit.labelIndex).isDeleted() || image->labels.at(edit.labelIndex).text() != edit.before ||
            seen.contains({edit.imageIndex, edit.labelIndex}))
            return stale();
        seen.insert({edit.imageIndex, edit.labelIndex});
    }
    QVector<LabelChange> changes;
    for (const auto& edit : edits) {
        const auto& page = m_project.images().at(edit.imageIndex);
        LabelChange change;
        change.pageId = page.id;
        change.labelId = page.labels.at(edit.labelIndex).id();
        change.text = edit.after;
        changes.append(std::move(change));
    }
    const auto committed = commitChanges(std::move(changes), commandText);
    if (!committed)
        return stale();
    return !committed->changedLabels.isEmpty();
}

bool LabelEditController::validatePlan(const ProjectEditPlan& plan) const
{
    return QThread::currentThread() == m_ownerThread && ProjectEditDelta::prepare(m_project, plan).has_value();
}

std::expected<LabelCommitReceipt, LabelCommitError> LabelEditController::commitChanges(QVector<LabelChange> changes,
                                                                                       const QString& commandText)
{
    return commitPlan({std::move(changes), {}}, commandText);
}

void LabelEditController::notifyBatch(const core::Project& previous)
{
    markDirty();
    if (m_projectChanged)
        m_projectChanged(previous);
}

std::expected<LabelCommitReceipt, LabelCommitError>
LabelEditController::commitPlan(const ProjectEditPlan& plan, const QString& commandText, const QString& message)
{
    if (QThread::currentThread() != m_ownerThread)
        return std::unexpected(LabelCommitError::WrongThread);
    const auto delta = ProjectEditDelta::prepare(m_project, plan);
    if (!delta)
        return std::unexpected(delta.error());
    if (delta->empty())
        return delta->receipt;
    const auto previous = beforeBatch(m_project);
    if (!delta->apply(m_project, true))
        return std::unexpected(LabelCommitError::InvalidChange);
    const auto replay = [this, change = *delta](bool forward) {
        const auto before = beforeBatch(m_project);
        if (change.apply(m_project, forward))
            notifyBatch(before);
    };
    pushUndo(commandText, message, [replay] { replay(false); }, [replay] { replay(true); });
    notifyBatch(previous);
    return delta->receipt;
}

} // namespace labelqt::services
