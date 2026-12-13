#include "services/automation/AutomationCommand.h"

#include "services/automation/AutomationManifestParser.h"
#include "services/io/BoundedJsonIo.h"
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QRegularExpression>

namespace labelqt::services::AutomationCommand {
namespace {
bool keys(const QJsonObject& obj, const QStringList& allowed)
{
    for (auto it = obj.begin(); it != obj.end(); ++it)
        if (!allowed.contains(it.key()))
            return false;
    return true;
}

bool identifier(const QString& name)
{
    static const QRegularExpression pattern(R"(\A[A-Za-z][A-Za-z0-9_]{0,63}\z)");
    return pattern.match(name).hasMatch();
}

bool parseParameters(const QJsonValue& value, AutomationScript& command)
{
    if (value.isUndefined())
        return true;
    if (!value.isArray() || value.toArray().size() > 32)
        return false;
    QSet<QString> seen;
    for (const auto& item : value.toArray()) {
        const auto obj = item.toObject();
        AutomationParameter p;
        p.key = obj.value("key").toString();
        p.label = obj.value("label").toString(p.key);
        p.type = obj.value("type").toString();
        if (!identifier(p.key) || seen.contains(p.key) || p.label.trimmed().isEmpty() ||
            (obj.contains("label") && !obj.value("label").isString()))
            return false;
        seen.insert(p.key);
        QStringList allowed{"key", "type", "label"};
        const auto initial = obj.value("default");
        if (p.type == "group") {
            command.task.groups = true;
        }
        else if (p.type == "integer") {
            allowed.append({"min", "max", "default"});
            for (const auto& key : {"min", "max", "default"})
                if (!BoundedJsonIo::isInteger(obj.value(key), -1000000, 1000000))
                    return false;
            p.minimum = obj.value("min").toInt();
            p.maximum = obj.value("max").toInt();
            if (initial.toInt() < p.minimum || initial.toInt() > p.maximum)
                return false;
        }
        else if (p.type == "boolean") {
            allowed.append("default");
            if (!initial.isBool())
                return false;
        }
        else if (p.type == "text" || p.type == "enum") {
            allowed.append("default");
            if (!initial.isUndefined() && !initial.isString())
                return false;
            if (p.type == "enum") {
                allowed.append("options");
                for (const auto& option : obj.value("options").toArray()) {
                    if (option.toString().trimmed().isEmpty() || p.options.contains(option.toString()))
                        return false;
                    p.options.append(option.toString());
                }
                if (!p.options.contains(initial.toString()))
                    return false;
            }
        }
        else
            return false;
        if (!keys(obj, allowed))
            return false;
        p.defaultValue = initial.toVariant().toString();
        command.parameters.append(p);
    }
    return true;
}

bool parseAccess(const QJsonObject& obj, AutomationScript& command)
{
    static const QMap<QString, AutomationScope> scopes{{"selectedLabels", AutomationScope::SelectedLabels},
                                                       {"currentPage", AutomationScope::CurrentPage},
                                                       {"pageRange", AutomationScope::PageRange},
                                                       {"project", AutomationScope::Project}};
    static const QMap<QString, ProjectField> fields{{"label.text", ProjectField::Text},
                                                    {"label.position", ProjectField::Position},
                                                    {"label.group", ProjectField::Group},
                                                    {"label.delete", ProjectField::Deleted}};
    static const QMap<QString, StructureAction> operations{{"group.create", StructureAction::CreateGroup},
                                                           {"group.rename", StructureAction::RenameGroup},
                                                           {"group.remove", StructureAction::RemoveGroup},
                                                           {"group.reorder", StructureAction::OrderGroups},
                                                           {"label.reorder", StructureAction::OrderLabels}};
    for (const auto& target : obj.value("targets").toArray()) {
        const auto it = scopes.constFind(target.toString());
        if (it == scopes.cend() || command.targets.contains(it.value()))
            return false;
        command.targets.append(it.value());
    }
    auto& task = command.task;
    task.pageOrder = true;
    for (bool writing : {false, true}) {
        const auto list = obj.value(writing ? "propose" : "read");
        if (!list.isArray())
            return false;
        auto& set = writing ? task.writeFields : task.readFields;
        for (const auto& value : list.toArray()) {
            if (writing && value.toString() == "label.create" && !task.allowCreate) {
                task.allowCreate = true;
                continue;
            }
            if (const auto op = operations.constFind(value.toString()); writing && op != operations.cend()) {
                if (task.structureAccess.contains(*op))
                    return false;
                task.structureAccess.insert(*op);
                continue;
            }
            const auto it = fields.constFind(value.toString());
            if (it == fields.cend() || set.contains(it.value()) || (!writing && it.value() == ProjectField::Deleted))
                return false;
            set.insert(it.value());
        }
    }
    if (task.allowCreate && command.targets.contains(AutomationScope::SelectedLabels))
        return false;
    task.groups =
        hasGroupAccess(task.structureAccess) || task.allowCreate || task.writeFields.contains(ProjectField::Group);
    return !command.targets.isEmpty();
}
} // namespace

std::expected<QVector<AutomationScript>, QString> parse(const QJsonObject& manifest)
{
    static const QRegularExpression packageId(R"(\A[a-z][a-z0-9-]*(?:\.[a-z][a-z0-9-]*)+\z)");
    static const QRegularExpression version(R"(\A[0-9]+\.[0-9]+\.[0-9]+\z)");
    const auto id = manifest.value("id").toString();
    const auto release = manifest.value("version").toString();
    const auto commands = manifest.value("commands").toArray();
    const QJsonObject runtime{{"kind", "python"}, {"requires", ">=3.10"}};
    if (!keys(manifest, {"apiVersion", "id", "name", "version", "runtime", "commands"}) ||
        !packageId.match(id).hasMatch() || !version.match(release).hasMatch() || commands.isEmpty() ||
        commands.size() > 64 || (manifest.contains("runtime") && manifest.value("runtime").toObject() != runtime))
        return std::unexpected(AutomationManifestParser::packageError());

    QVector<AutomationScript> scripts;
    QSet<QString> ids;
    for (const auto& item : commands) {
        const auto obj = item.toObject();
        const auto name = obj.value("id").toString();
        const auto entry = obj.value("entry").toString().split(':');
        AutomationScript command;
        command.name = obj.value("title").toString();
        if (!keys(obj, {"id", "title", "entry", "description", "read", "propose", "targets", "parameters", "when"}) ||
            !identifier(name) || ids.contains(name) || command.name.trimmed().isEmpty() || entry.size() != 2 ||
            (obj.contains("description") && !obj.value("description").isString()) || !identifier(entry.first()) ||
            !identifier(entry.last()) ||
            (obj.contains("when") && obj.value("when") != QJsonValue(QJsonArray{"hasProject"})) ||
            !parseAccess(obj, command) || !parseParameters(obj.value("parameters"), command))
            return std::unexpected(AutomationManifestParser::packageError());
        ids.insert(name);
        command.id = QStringLiteral("v3:%1:%2").arg(id, name);
        command.entryPath = entry.first() + ".py";
        command.function = entry.last();
        command.version = release;
        command.description = obj.value("description").toString();
        scripts.append(command);
    }
    return scripts;
}

QJsonObject input(const AutomationScript& command, const ProjectTaskSnapshot& snapshot, const QJsonObject& parameters)
{
    auto input = AutomationProtocol::input(snapshot, parameters);
    input.insert("apiVersion", AutomationProtocol::commandVersion);
    input.insert("command", command.id);
    input.remove("metadata");
    input.remove("selection");
    const auto ids = [](const QVector<QUuid>& values) {
        QJsonArray result;
        for (const auto& value : values)
            result.append(value.toString(QUuid::WithoutBraces));
        return result;
    };
    input.insert("groupOrder", ids(snapshot.groupOrder));
    input.insert("targetGroups", ids(snapshot.targetGroups));
    QJsonArray groupParameters;
    for (const auto& p : command.parameters)
        if (p.type == "group")
            groupParameters.append(p.key);
    input.insert("groupParameters", groupParameters);
    return input;
}

std::expected<QStringList, QString> arguments(const QDir& temporary, const AutomationScript& command)
{
    if (!temporary.mkdir("labelqt"))
        return std::unexpected(AutomationManifestParser::packageError());
    for (const auto& file : {"labelqt/__init__.py", "labelqt/runner.py"}) {
        const QString path = QString::fromLatin1(file);
        if (!QFile::copy(":/automation/" + path, temporary.filePath(path)))
            return std::unexpected(AutomationManifestParser::packageError());
    }
    // Bootstrap only the trusted SDK; the extension directory is added after its imports.
    return QStringList{"-I",
                       "-B",
                       "-c",
                       "import sys; sys.path.insert(0,sys.argv.pop(1)); from labelqt.runner import main; main()",
                       temporary.absolutePath(),
                       command.entryPath,
                       command.function};
}
} // namespace labelqt::services::AutomationCommand
