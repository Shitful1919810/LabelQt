#include "services/label/ProjectEditDelta.h"

#include "core/LabelPlusDocument.h"
#include "core/ProjectIdentityService.h"
#include <QSet>
#include <cmath>

namespace labelqt::services {
namespace {
using Names = QHash<QUuid, QString>;

bool validFields(const LabelChange& change, const Names& groups)
{
    if (change.text && !core::LabelPlusDocument::validateLabelText(*change.text))
        return false;
    if (change.groupId && !groups.contains(*change.groupId))
        return false;
    if (change.position) {
        const auto p = *change.position;
        if (!std::isfinite(p.x()) || !std::isfinite(p.y()) || p.x() < 0 || p.x() > 1 || p.y() < 0 || p.y() > 1)
            return false;
    }
    return true;
}

bool resolveGroups(const core::Project& project, const ProjectStructure& structure, Names& names, QVector<QUuid>& order,
                   QHash<QUuid, QUuid>& refs)
{
    QSet<QUuid> removed;
    for (const auto& group : project.groups()) {
        const auto id = project.groupId(group);
        if (structure.removed.contains(id))
            removed.insert(id);
        else {
            names.insert(id, structure.renamed.value(id, group));
            order.append(id);
        }
    }
    for (const auto id : structure.renamed.keys())
        if (!names.contains(id))
            return false;
    for (const auto& group : structure.created) {
        if (group.ref.isNull() || names.contains(group.ref) || structure.removed.contains(group.ref))
            return false;
        refs.insert(group.ref, QUuid::createUuid());
        names.insert(group.ref, group.name);
        order.append(group.ref);
    }
    for (auto it = structure.removed.cbegin(); it != structure.removed.cend(); ++it)
        if (!removed.contains(it.key()) || !names.contains(it.value()))
            return false; // Fallback must survive. Reject chains and cycles as well.
    if (!structure.groupOrder.isEmpty())
        order = structure.groupOrder;
    return !order.isEmpty() && order.size() == names.size();
}

// Only replace slots occupied by the requested IDs. Untargeted labels and tombstones stay put.
bool permute(QVector<core::Label>& labels, const QVector<QUuid>& order)
{
    if (order.isEmpty())
        return true;
    const QSet<QUuid> wanted(order.begin(), order.end());
    QHash<QUuid, core::Label> selected;
    QVector<int> positions;
    for (int i = 0; i < labels.size(); ++i) {
        const auto& label = labels.at(i);
        if (wanted.contains(label.id())) {
            selected.insert(label.id(), label);
            positions.append(i);
        }
    }
    if (selected.size() != order.size())
        return false;
    for (int i = 0; i < positions.size(); ++i)
        labels[positions.at(i)] = selected.value(order.at(i));
    return true;
}
} // namespace

std::expected<ProjectEditDelta, LabelCommitError> ProjectEditDelta::prepare(const core::Project& project,
                                                                            const ProjectEditPlan& plan)
{
    if (!core::ProjectIdentityService::valid(project))
        return std::unexpected(LabelCommitError::InvalidIdentity);
    const auto invalid = std::unexpected(LabelCommitError::InvalidChange);
    ProjectEditDelta delta;
    const auto& structure = plan.structure;
    Names groups;
    QVector<QUuid> order;
    QHash<QUuid, QUuid> refs;
    if (!resolveGroups(project, structure, groups, order, refs))
        return invalid;
    Catalog catalog;
    for (auto id : order) {
        const auto name = groups.value(id);
        if (!core::LabelPlusDocument::isValidGroupName(name) || catalog.ids.contains(name))
            return invalid;
        catalog.names.append(name);
        catalog.ids.insert(name, refs.value(id, id));
    }
    if (catalog.names != project.groups() || catalog.ids != project.groupIds())
        delta.m_groups.emplace(Catalog{project.groups(), project.groupIds()}, std::move(catalog));

    QHash<QUuid, QHash<QUuid, const LabelChange*>> updates;
    QHash<QUuid, QVector<const LabelChange*>> additions;
    for (const auto& change : plan.changes) {
        if (!validFields(change, groups))
            return invalid;
        if (change.labelId.isNull()) {
            if (!change.text || !change.groupId || !change.position || change.deleted.value_or(false))
                return invalid;
            additions[change.pageId].append(&change);
        }
        else {
            auto& page = updates[change.pageId];
            if (page.contains(change.labelId) || !change.creationRef.isNull())
                return invalid;
            page.insert(change.labelId, &change);
        }
    }

    auto orders = structure.labelOrders;
    for (const auto& page : project.images()) {
        if (structure.removed.isEmpty() && structure.renamed.isEmpty() && !updates.contains(page.id) &&
            !orders.contains(page.id) && !additions.contains(page.id))
            continue;
        Page batch;
        auto requested = updates.take(page.id);
        auto sequence = orders.take(page.id);
        if (structure.labelOrders.contains(page.id) && sequence.isEmpty())
            return invalid;
        const QSet<QUuid> sorting(sequence.begin(), sequence.end());
        for (const auto& label : page.labels) {
            const auto* change = requested.take(label.id());
            if (change && label.isDeleted())
                return invalid;
            const auto group = project.groupId(label.group());
            const auto target = change && change->groupId ? *change->groupId : structure.removed.value(group, group);
            if (!groups.contains(target))
                return invalid;
            Fields before, after;
            if (change && change->text && *change->text != label.text()) {
                before.text = label.text();
                after.text = change->text;
            }
            if (change && change->position && *change->position != label.position()) {
                before.position = label.position();
                after.position = change->position;
            }
            if (change && change->deleted.value_or(false)) {
                before.deleted = false;
                after.deleted = true;
            }
            if (groups.value(target) != label.group()) {
                before.group = label.group();
                after.group = groups.value(target);
            }
            if (after.text || after.position || after.group || after.deleted) {
                batch.edits.insert(label.id(), {before, after});
                delta.receipt.changedLabels.append(label.id());
            }
            if (sorting.contains(label.id())) {
                if (label.isDeleted() || after.deleted)
                    return invalid;
                batch.beforeOrder.append(label.id());
            }
        }
        if (!requested.isEmpty())
            return invalid;
        for (const auto* change : additions.take(page.id)) {
            core::Label label(*change->text, groups.value(*change->groupId), *change->position);
            const auto ref = change->creationRef;
            if (!ref.isNull()) {
                if (refs.contains(ref) || !sorting.contains(ref))
                    return invalid;
                refs.insert(ref, label.id());
                batch.beforeOrder.append(label.id());
            }
            else if (!sequence.isEmpty())
                return invalid;
            delta.receipt.changedLabels.append(label.id());
            delta.receipt.createdLabels.append(label.id());
            batch.additions.append(std::move(label));
        }
        for (auto id : sequence)
            batch.afterOrder.append(refs.value(id, id));
        if (batch.beforeOrder.size() != sequence.size() ||
            QSet<QUuid>(batch.beforeOrder.begin(), batch.beforeOrder.end()) !=
                QSet<QUuid>(batch.afterOrder.begin(), batch.afterOrder.end()))
            return invalid;
        if (batch.beforeOrder == batch.afterOrder) {
            batch.beforeOrder.clear();
            batch.afterOrder.clear();
        }
        if (!batch.edits.isEmpty() || !batch.additions.isEmpty() || !batch.afterOrder.isEmpty())
            delta.m_pages.insert(page.id, std::move(batch));
    }
    if (!orders.isEmpty() || !updates.isEmpty() || !additions.isEmpty())
        return std::unexpected(LabelCommitError::InvalidIdentity);
    if (!refs.isEmpty()) {
        if (refs.contains(project.id()))
            return invalid;
        for (auto id : project.groupIds())
            if (refs.contains(id))
                return invalid;
        for (const auto& page : project.images()) {
            if (refs.contains(page.id))
                return invalid;
            for (const auto& label : page.labels)
                if (refs.contains(label.id()))
                    return invalid;
        }
    }
    return delta;
}

bool ProjectEditDelta::apply(core::Project& project, bool forward) const
{
    // Stage only touched label vectors. No observer can see a partially replayed transaction.
    QHash<int, QVector<core::Label>> staged;
    for (int i = 0; i < project.images().size(); ++i) {
        const auto& page = project.images().at(i);
        const auto it = m_pages.constFind(page.id);
        if (it == m_pages.cend())
            continue;
        auto& labels = staged[i];
        labels = page.labels;
        qsizetype found = 0;
        for (auto& label : labels) {
            const auto edit = it->edits.constFind(label.id());
            if (edit == it->edits.cend())
                continue;
            const auto& fields = forward ? edit->second : edit->first;
            if (fields.text)
                label.setText(*fields.text);
            if (fields.position)
                label.setPosition(*fields.position);
            if (fields.group)
                label.setGroup(*fields.group);
            if (fields.deleted)
                label.setDeleted(*fields.deleted);
            ++found;
        }
        if (found != it->edits.size())
            return false;
        if (forward)
            labels.append(it->additions);
        if (!permute(labels, forward ? it->afterOrder : it->beforeOrder))
            return false;
        if (!forward && !it->additions.isEmpty()) {
            QSet<QUuid> ids;
            for (const auto& label : it->additions)
                ids.insert(label.id());
            if (labels.removeIf([&](const auto& label) { return ids.contains(label.id()); }) != ids.size())
                return false;
        }
    }
    if (staged.size() != m_pages.size())
        return false;
    if (m_groups) {
        const auto& groups = forward ? m_groups->second : m_groups->first;
        project.restoreGroups(groups.names, groups.ids);
    }
    for (auto it = staged.begin(); it != staged.end(); ++it)
        project.images()[it.key()].labels = std::move(it.value());
    return true;
}
} // namespace labelqt::services
