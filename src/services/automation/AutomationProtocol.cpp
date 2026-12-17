#include "services/automation/AutomationProtocol.h"

#include <QCoreApplication>
#include <QJsonArray>
#include <cmath>

namespace labelqt::services::AutomationProtocol {
namespace {
QString invalid()
{
    return QCoreApplication::translate("AutomationController",
                                       "The script returned invalid or unauthorized changes. No changes were applied.");
}

bool keys(const QJsonObject& object, const QStringList& allowed)
{
    for (auto it = object.begin(); it != object.end(); ++it)
        if (!allowed.contains(it.key()))
            return false;
    return true;
}

QUuid id(const QJsonValue& value)
{
    if (!value.isString())
        return {};
    const QUuid uuid(value.toString());
    return uuid.toString(QUuid::WithoutBraces) == value.toString() ? uuid : QUuid{};
}

bool readOrder(const QJsonValue& value, QVector<QUuid>& order, qsizetype& budget)
{
    if (!value.isArray() || value.toArray().isEmpty() || (budget -= value.toArray().size()) < 0)
        return false;
    QSet<QUuid> seen;
    for (const auto& entry : value.toArray()) {
        const auto key = id(entry);
        if (key.isNull() || seen.contains(key))
            return false;
        order.append(key);
        seen.insert(key);
    }
    return true;
}

bool readStructure(const QJsonValue& value, ProjectStructure& result, qsizetype budget)
{
    const auto obj = value.toObject();
    if (obj.isEmpty() || !keys(obj, {"createGroups", "renameGroups", "removeGroups", "groupOrder", "labelOrders"}))
        return false;
    QSet<QUuid> groups;
    for (auto it = obj.constBegin(); it != obj.constEnd(); ++it) {
        if (it.key() == "groupOrder") {
            if (!readOrder(*it, result.groupOrder, budget))
                return false;
            continue;
        }
        if (!it->isArray() || it->toArray().isEmpty() || (budget -= it->toArray().size()) < 0)
            return false;
        for (const auto& entry : it->toArray()) {
            const auto operation = entry.toObject();
            if (it.key() == "labelOrders") {
                const auto page = id(operation.value("pageId"));
                if (page.isNull() || !keys(operation, {"pageId", "labels"}) || result.labelOrders.contains(page) ||
                    !readOrder(operation.value("labels"), result.labelOrders[page], budget))
                    return false;
                continue;
            }
            const auto create = it.key() == "createGroups";
            const auto key = id(operation.value(create ? "ref" : "id"));
            if (key.isNull() || groups.contains(key))
                return false;
            groups.insert(key);
            if (it.key() == "removeGroups") {
                const auto fallback = id(operation.value("fallback"));
                if (fallback.isNull() || !keys(operation, {"id", "fallback"}))
                    return false;
                result.removed.insert(key, fallback);
                continue;
            }
            const auto name = operation.value("name").toString();
            if (name.isEmpty() || name.size() > 256 || !keys(operation, {create ? "ref" : "id", "name"}))
                return false;
            if (create)
                result.created.append({key, name});
            else
                result.renamed.insert(key, name);
        }
    }
    return true;
}

QString wireId(QUuid value)
{
    return value.toString(QUuid::WithoutBraces);
}

std::expected<QSet<ProjectField>, QString> fields(const QJsonValue& value, bool write)
{
    if (!value.isArray())
        return std::unexpected(invalid());
    const QMap<QString, ProjectField> known{{"text", ProjectField::Text},
                                            {"position", ProjectField::Position},
                                            {"group", ProjectField::Group},
                                            {"deleted", ProjectField::Deleted},
                                            {"imageSource", ProjectField::ImageSource}};
    QSet<ProjectField> result;
    for (const auto& entry : value.toArray()) {
        const auto it = known.constFind(entry.toString());
        if (it == known.cend() || result.contains(it.value()) || (write && it.value() == ProjectField::ImageSource))
            return std::unexpected(invalid());
        result.insert(it.value());
    }
    return result;
}
} // namespace

std::expected<AutomationTaskSpec, QString> parseTaskSpec(const QJsonObject& object)
{
    const auto invalidScope = [] {
        return std::unexpected(QCoreApplication::translate(
            "AutomationService", "A version 2 manifest with a valid task scope is required."));
    };
    if (!keys(object, {"scope", "read", "write", "allowCreate", "pageOrder", "groups", "metadata", "allowBlindWrites"}))
        return invalidScope();
    AutomationTaskSpec spec;
    const auto scope = object.value("scope").toString();
    if (scope == "project")
        spec.scope = AutomationScope::Project;
    else if (scope == "currentPage")
        spec.scope = AutomationScope::CurrentPage;
    else if (scope == "selectedLabels")
        spec.scope = AutomationScope::SelectedLabels;
    else
        return invalidScope();
    const auto read = fields(object.value("read"), false);
    const auto write = fields(object.value("write"), true);
    if (!read || !write)
        return invalidScope();
    spec.readFields = *read;
    spec.writeFields = *write;
    for (const auto& key : {"allowCreate", "pageOrder", "groups", "metadata", "allowBlindWrites"})
        if (object.contains(key) && !object.value(key).isBool())
            return invalidScope();
    // Older v2 hosts disclosed write targets too. Never silently replace those values with None.
    auto disclosed = *read;
    disclosed.insert(ProjectField::Deleted);
    if (!object.value("allowBlindWrites").toBool() && !disclosed.contains(*write))
        return std::unexpected(QCoreApplication::translate(
            "AutomationService", "Declare written fields in read or explicitly set allowBlindWrites to true."));
    spec.allowCreate = object.value("allowCreate").toBool();
    spec.pageOrder = object.value("pageOrder").toBool();
    spec.groups = object.value("groups").toBool();
    spec.metadata = object.value("metadata").toBool();
    if (spec.allowCreate && spec.scope == AutomationScope::SelectedLabels)
        return invalidScope();
    return spec;
}

QJsonObject input(const ProjectTaskSnapshot& snapshot, const QJsonObject& parameters, QJsonObject selection)
{
    QJsonArray labels;
    for (const auto& label : snapshot.labels) {
        QJsonObject value{{"id", wireId(label.id)}, {"pageId", wireId(label.pageId)}, {"deleted", label.deleted}};
        if (label.text)
            value.insert("text", *label.text);
        if (label.position)
            value.insert("position", QJsonObject{{"x", label.position->x()}, {"y", label.position->y()}});
        if (label.groupId)
            value.insert("groupId", wireId(*label.groupId));
        labels.append(value);
    }
    QJsonArray pages;
    for (const auto page : snapshot.pages) {
        QJsonObject value{{"id", wireId(page)}};
        if (snapshot.imageSources.contains(page)) {
            const auto& source = snapshot.imageSources[page];
            value.insert("imageSource", QJsonObject{{"name", source.name}, {"path", source.path}});
        }
        pages.append(value);
    }
    QJsonObject groups;
    for (auto it = snapshot.groups.cbegin(); it != snapshot.groups.cend(); ++it)
        groups.insert(wireId(it.key()), it.value());
    return {{"apiVersion", version},
            {"taskId", wireId(snapshot.taskId)},
            {"sessionId", wireId(snapshot.sessionId)},
            {"projectId", wireId(snapshot.projectId)},
            {"revision", QString::number(snapshot.revision)},
            {"parameters", parameters},
            {"selection", selection},
            {"pages", pages},
            {"labels", labels},
            {"groups", groups},
            {"metadata", QJsonArray::fromStringList(snapshot.metadata)}};
}

std::expected<AutomationTaskResult, QString> result(const QJsonObject& object, int expectedVersion)
{
    QStringList allowed{"apiVersion", "taskId", "sessionId", "changes"};
    if (expectedVersion == commandVersion)
        allowed.append({"diagnostics", "structure"});
    else if (expectedVersion == version)
        allowed.append({"summary", "title", "text", "quiet"});
    else
        return std::unexpected(invalid());
    if (!keys(object, allowed) || object.value("apiVersion") != QJsonValue(expectedVersion) ||
        !object.value("changes").isArray())
        return std::unexpected(invalid());
    AutomationTaskResult result;
    result.taskId = id(object.value("taskId"));
    result.sessionId = id(object.value("sessionId"));
    if (result.taskId.isNull() || result.sessionId.isNull())
        return std::unexpected(invalid());
    for (const auto& key : {"summary", "title", "text"})
        if (object.contains(key) && !object.value(key).isString())
            return std::unexpected(invalid());
    if (object.contains("quiet") && !object.value("quiet").isBool())
        return std::unexpected(invalid());
    result.summary = object.value("summary").toString();
    result.title = object.value("title").toString();
    result.text = object.value("text").toString();
    result.quiet = object.value("quiet").toBool();
    const auto changes = object.value("changes").toArray();
    if (object.contains("diagnostics") && !object.value("diagnostics").isArray())
        return std::unexpected(invalid());
    const auto diagnostics = object.value("diagnostics").toArray();
    if (changes.size() + diagnostics.size() > 10000)
        return std::unexpected(invalid());
    if (object.contains("structure") &&
        !readStructure(object.value("structure"), result.structure, 10000 - changes.size() - diagnostics.size()))
        return std::unexpected(invalid());
    for (const auto& entry : diagnostics) {
        const auto row = entry.toObject();
        AutomationDiagnostic d{id(row.value("pageId")), id(row.value("labelId")), row.value("level").toString(),
                               row.value("code").toString(), row.value("message").toString()};
        if (!keys(row, {"pageId", "labelId", "level", "code", "message"}) || d.pageId.isNull() || d.labelId.isNull() ||
            (d.level != "info" && d.level != "warning" && d.level != "error") || d.code.trimmed().isEmpty() ||
            d.code.size() > 80 || d.message.trimmed().isEmpty() || d.message.size() > 4096 ||
            d.message.contains(QChar::Null) || d.code.contains(QChar::Null))
            return std::unexpected(invalid());
        result.diagnostics.append(d);
    }
    QSet<QUuid> targets;
    qsizetype textSize = 0;
    QStringList changeKeys{"pageId", "labelId", "text", "groupId", "position", "deleted"};
    if (expectedVersion == commandVersion)
        changeKeys.append("ref");
    for (const auto& entry : changes) {
        if (!entry.isObject())
            return std::unexpected(invalid());
        const auto value = entry.toObject();
        if (!keys(value, changeKeys))
            return std::unexpected(invalid());
        LabelChange change;
        change.pageId = id(value.value("pageId"));
        if (change.pageId.isNull())
            return std::unexpected(invalid());
        if (value.contains("ref")) {
            change.creationRef = id(value.value("ref"));
            if (change.creationRef.isNull() || value.contains("labelId") || targets.contains(change.creationRef) ||
                !result.structure.labelOrders.contains(change.pageId))
                return std::unexpected(invalid());
            targets.insert(change.creationRef);
        }
        if (value.contains("labelId")) {
            change.labelId = id(value.value("labelId"));
            if (change.labelId.isNull() || targets.contains(change.labelId))
                return std::unexpected(invalid());
            targets.insert(change.labelId);
        }
        if (value.contains("text")) {
            if (!value.value("text").isString())
                return std::unexpected(invalid());
            change.text = value.value("text").toString();
            textSize += change.text->size();
            if (textSize > 4 * 1024 * 1024)
                return std::unexpected(invalid());
        }
        if (value.contains("groupId")) {
            change.groupId = id(value.value("groupId"));
            if (change.groupId->isNull())
                return std::unexpected(invalid());
        }
        if (value.contains("position")) {
            const auto position = value.value("position").toObject();
            if (!keys(position, {"x", "y"}) || !position.value("x").isDouble() || !position.value("y").isDouble())
                return std::unexpected(invalid());
            const auto x = position.value("x").toDouble(), y = position.value("y").toDouble();
            if (!std::isfinite(x) || !std::isfinite(y) || x < 0 || x > 1 || y < 0 || y > 1)
                return std::unexpected(invalid());
            change.position = QPointF(x, y);
        }
        if (value.contains("deleted")) {
            if (!value.value("deleted").isBool())
                return std::unexpected(invalid());
            change.deleted = value.value("deleted").toBool();
            if (expectedVersion == commandVersion &&
                (!*change.deleted || change.labelId.isNull() || change.text || change.position || change.groupId))
                return std::unexpected(invalid());
        }
        if ((!change.text && !change.groupId && !change.position && !change.deleted) ||
            (change.labelId.isNull() &&
             (!change.text || !change.groupId || !change.position || change.deleted.value_or(false))))
            return std::unexpected(invalid());
        result.changes.append(std::move(change));
    }
    return result;
}
} // namespace labelqt::services::AutomationProtocol
