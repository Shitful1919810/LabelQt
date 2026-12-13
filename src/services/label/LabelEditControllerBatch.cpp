#include "services/label/LabelEditController.h"

#include "core/LabelPlusDocument.h"
#include "core/ProjectIdentityService.h"
#include <QCoreApplication>
#include <QSet>
#include <cmath>
#include <utility>

namespace labelqt::services {
namespace {
// A batch can cover thousands of labels. Build each touched page's index once,
// never cache row numbers across a mutation or an undo/redo boundary.
class BatchIndex {
public:
    explicit BatchIndex(const labelqt::core::Project& project) : m_pages(project.images())
    {
        for (int i = 0; i < m_pages.size(); ++i)
            m_pageRows.insert(m_pages.at(i).id, i);
    }

    QPair<int, int> locate(const LabelChange& change)
    {
        const int page = m_pageRows.value(change.pageId, -1);
        if (page < 0 || change.labelId.isNull())
            return {page, -1};
        if (!m_labelRows.contains(page)) {
            const auto& labels = m_pages.at(page).labels;
            auto& rows = m_labelRows[page];
            rows.reserve(labels.size());
            for (int i = 0; i < labels.size(); ++i)
                rows.insert(labels.at(i).id(), i);
        }
        return {page, m_labelRows[page].value(change.labelId, -1)};
    }

private:
    const QVector<labelqt::core::ImageEntry>& m_pages;
    QHash<QUuid, int> m_pageRows;
    QHash<int, QHash<QUuid, int>> m_labelRows;
};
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

std::expected<QVector<LabelEditController::CommittedLabelChange>, LabelCommitError>
LabelEditController::prepareChanges(const QVector<LabelChange>& changes) const
{
    if (QThread::currentThread() != m_ownerThread)
        return std::unexpected(LabelCommitError::WrongThread);
    if (!labelqt::core::ProjectIdentityService::valid(m_project))
        return std::unexpected(LabelCommitError::InvalidIdentity);
    QVector<CommittedLabelChange> committed;
    QSet<QUuid> seen;
    const auto& pages = std::as_const(m_project).images();
    BatchIndex index(m_project);
    for (auto change : changes) {
        const auto [page, row] = index.locate(change);
        if (page < 0)
            return std::unexpected(LabelCommitError::InvalidIdentity);
        if (change.text && !labelqt::core::LabelPlusDocument::validateLabelText(*change.text))
            return std::unexpected(LabelCommitError::InvalidChange);
        if (change.groupId && m_project.groupName(*change.groupId).isEmpty())
            return std::unexpected(LabelCommitError::InvalidChange);
        if (change.position &&
            (!std::isfinite(change.position->x()) || !std::isfinite(change.position->y()) || change.position->x() < 0 ||
             change.position->x() > 1 || change.position->y() < 0 || change.position->y() > 1))
            return std::unexpected(LabelCommitError::InvalidChange);
        if (change.labelId.isNull()) {
            if (!change.text || !change.groupId || !change.position || change.deleted.value_or(false))
                return std::unexpected(LabelCommitError::InvalidChange);
            labelqt::core::Label label(*change.text, m_project.groupName(*change.groupId), *change.position);
            change.labelId = label.id();
            committed.append({change, {}, std::move(label)});
            continue;
        }
        if (row < 0 || seen.contains(change.labelId))
            return std::unexpected(LabelCommitError::InvalidChange);
        const auto* label = &pages.at(page).labels.at(row);
        if (label->isDeleted())
            return std::unexpected(LabelCommitError::InvalidChange);
        seen.insert(change.labelId);
        LabelChange reverse;
        reverse.pageId = change.pageId;
        reverse.labelId = change.labelId;
        if (change.text && *change.text != label->text())
            reverse.text = label->text();
        else
            change.text.reset();
        if (change.groupId && *change.groupId != m_project.groupId(label->group()))
            reverse.groupId = m_project.groupId(label->group());
        else
            change.groupId.reset();
        if (change.position && *change.position != label->position())
            reverse.position = label->position();
        else
            change.position.reset();
        if (change.deleted && *change.deleted != label->isDeleted())
            reverse.deleted = label->isDeleted();
        else
            change.deleted.reset();
        if (change.text || change.groupId || change.position || change.deleted)
            committed.append({std::move(change), std::move(reverse), {}});
    }
    return committed;
}

bool LabelEditController::validateChanges(const QVector<LabelChange>& changes) const
{
    return prepareChanges(changes).has_value();
}

std::expected<LabelCommitReceipt, LabelCommitError> LabelEditController::commitChanges(QVector<LabelChange> changes,
                                                                                       const QString& commandText)
{
    const auto prepared = prepareChanges(changes);
    if (!prepared)
        return std::unexpected(prepared.error());
    const auto& committed = *prepared;
    LabelCommitReceipt receipt;
    for (const auto& item : committed) {
        receipt.changedLabels.append(item.forward.labelId);
        if (item.addition)
            receipt.createdLabels.append(item.forward.labelId);
    }
    if (committed.isEmpty())
        return receipt;
    // Mutation and history registration complete before notifying observers or entering any event loop.
    if (!applyCommittedChanges(committed, true))
        return std::unexpected(LabelCommitError::InvalidChange);
    pushUndo(
        commandText, {},
        [this, committed] {
            if (!applyCommittedChanges(committed, false))
                return;
            markDirty();
            if (m_projectChanged)
                m_projectChanged();
        },
        [this, committed] {
            if (!applyCommittedChanges(committed, true))
                return;
            markDirty();
            if (m_projectChanged)
                m_projectChanged();
        });
    markDirty();
    if (m_projectChanged)
        m_projectChanged();
    return receipt;
}

bool LabelEditController::applyCommittedChanges(const QVector<CommittedLabelChange>& changes, bool forward)
{
    QVector<QPair<int, int>> locations;
    BatchIndex index(m_project);
    QHash<int, QSet<QUuid>> removals;
    for (const auto& item : changes) {
        const auto location = index.locate(item.forward);
        const bool found = location.second >= 0;
        const bool shouldExist = !item.addition || !forward;
        if (location.first < 0 || found != shouldExist)
            return false;
        const auto& change = forward ? item.forward : item.reverse;
        if (change.groupId && m_project.groupName(*change.groupId).isEmpty())
            return false;
        locations.append(location);
        if (item.addition && !forward)
            removals[location.first].insert(item.forward.labelId);
    }
    // Resolve the entire replay first. No partially applied undo if a host invariant was violated.
    for (qsizetype i = 0; i < changes.size(); ++i) {
        const auto& item = changes.at(i);
        auto& page = m_project.images()[locations.at(i).first];
        if (item.addition) {
            if (forward)
                page.labels.append(*item.addition);
            continue;
        }
        const auto& change = forward ? item.forward : item.reverse;
        auto& label = page.labels[locations.at(i).second];
        if (change.text)
            label.setText(*change.text);
        if (change.groupId)
            label.setGroup(m_project.groupName(*change.groupId));
        if (change.position)
            label.setPosition(*change.position);
        if (change.deleted)
            label.setDeleted(*change.deleted);
    }
    // Keep the preflight row indices valid until all updates are done.
    for (auto it = removals.cbegin(); it != removals.cend(); ++it)
        m_project.images()[it.key()].labels.removeIf([&](const auto& label) { return it->contains(label.id()); });
    return true;
}

} // namespace labelqt::services
