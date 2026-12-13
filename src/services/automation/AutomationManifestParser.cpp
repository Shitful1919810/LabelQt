#include "services/automation/AutomationManifestParser.h"

#include "services/automation/AutomationCommand.h"
#include "services/io/BoundedJsonIo.h"
#include "services/io/FileRevision.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QRegularExpression>
#include <QSet>

#include <algorithm>

namespace labelqt::services::AutomationManifestParser {
namespace {
constexpr BoundedJsonIo::Limits manifestLimits{1024 * 1024, 20000};
constexpr qint64 maxEntryBytes = 16 * 1024 * 1024;
constexpr qint64 maxPackageBytes = 64 * 1024 * 1024;

bool validKey(const QString& key)
{
    return !key.isEmpty() && key == key.trimmed() && key.isValidUtf16() &&
           std::ranges::none_of(key, [](QChar c) { return c.category() == QChar::Other_Control; });
}

bool validId(const QString& id)
{
    return validKey(id) && !id.contains(':') && !id.contains('/') && !id.contains('\\');
}

bool link(const QFileInfo& info)
{
    return info.isSymLink() || info.isJunction();
}

bool packageFile(const QDir& directory, const QString& relative)
{
    if (!directory.exists() || link(QFileInfo(directory.absolutePath())) || !QDir::isRelativePath(relative) ||
        relative.contains(':') || relative.contains('\\') || !validKey(relative))
        return false;
    QString current = directory.absolutePath();
    for (const auto& component : relative.split('/')) {
        if (component.isEmpty() || component == "." || component == ".." || component.endsWith('.') ||
            component.endsWith(' '))
            return false;
        current = QDir(current).filePath(component);
        if (link(QFileInfo(current)))
            return false;
    }
    return QFileInfo(current).isFile();
}

std::expected<QByteArray, QString> manifestBytes(const QDir& directory)
{
    if (!packageFile(directory, "script.json"))
        return std::unexpected(packageError());
    return BoundedJsonIo::readBytes(directory.filePath("script.json"), manifestLimits.bytes, packageError());
}

// Bind credentials to the installed command, not to an ID or keychain address supplied by its author.
QByteArray fingerprint(const AutomationScript& script, const QByteArray& manifestHash, qint64& remaining)
{
    const QDir directory(script.directoryPath);
    const auto relative = directory.relativeFilePath(script.entryPath);
    if (!packageFile(directory, relative) || directory.filePath(relative) != script.entryPath)
        return {};
    const QFileInfo requirements(directory.filePath("requirements.txt"));
    const auto entrySize = QFileInfo(script.entryPath).size();
    if (link(requirements) || (requirements.exists() && !requirements.isFile()) ||
        requirements.size() > manifestLimits.bytes || entrySize > maxEntryBytes)
        return {};
    remaining -= entrySize + requirements.size();
    if (remaining < 0)
        return {};
    const auto entry = FileRevision::read(script.entryPath);
    const auto dependencies = FileRevision::read(requirements.filePath());
    if (!entry || !entry->exists || !dependencies || directory.canonicalPath().isEmpty())
        return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    hash.addData(directory.canonicalPath().toUtf8());
    hash.addData(QByteArrayView("\0", 1));
    hash.addData(script.id.toUtf8());
    hash.addData(manifestHash);
    hash.addData(entry->sha256);
    hash.addData(dependencies->sha256);
    return hash.result();
}

bool parseBindings(const QJsonObject& manifest, AutomationScript& script)
{
    static const QSet<QString> types{"text",    "textarea", "multiline", "group", "choice",    "select", "enum",
                                     "boolean", "bool",     "file",      "path",  "directory", "secret"};
    static const QRegularExpression environmentName(R"(\A[A-Za-z_][A-Za-z0-9_]*\z)");
    for (const auto& field : {"parameters", "secrets"})
        if (manifest.contains(field) && !manifest.value(field).isArray())
            return false;
    QSet<QString> keys;
    QSet<QString> aliases;
    for (const auto& value : manifest.value("parameters").toArray()) {
        const auto object = value.toObject();
        AutomationParameter parameter;
        parameter.key = object.value("key").toString();
        parameter.label = object.value("label").toString(parameter.key);
        parameter.type = object.value("type").toString().toLower();
        if (!validKey(parameter.key) || keys.contains(parameter.key) || !types.contains(parameter.type))
            return false;
        keys.insert(parameter.key);
        if (parameter.type == "secret") {
            parameter.secretKey = object.value("secretKey").toString(parameter.key);
            if (object.contains("default") || (object.contains("secretKey") && !object.value("secretKey").isString()) ||
                !validKey(parameter.secretKey) || aliases.contains(parameter.secretKey))
                return false;
            aliases.insert(parameter.secretKey);
        }
        else {
            parameter.defaultValue = object.value("default").toVariant().toString();
            for (const auto& option : object.value("options").toArray()) {
                const auto text = option.toVariant().toString().trimmed();
                if (!text.isEmpty())
                    parameter.options.append(text);
            }
            if ((parameter.type == "choice" || parameter.type == "select" || parameter.type == "enum") &&
                parameter.options.isEmpty())
                return false;
        }
        script.parameters.append(parameter);
    }

    QSet<QString> names;
    const auto reserveName = [&](const QString& name) {
        const auto normalized = name.toUpper();
        if (!environmentName.match(name).hasMatch() || names.contains(normalized))
            return false;
        names.insert(normalized);
        return true;
    };
    if (manifest.contains("environment") && !manifest.value("environment").isObject())
        return false;
    const auto environment = manifest.value("environment").toObject();
    for (auto it = environment.begin(); it != environment.end(); ++it) {
        if (!reserveName(it.key()) || !it.value().isString() || it.value().toString().contains(QChar::Null))
            return false;
        script.environment.insert(it.key(), it.value().toString());
    }
    for (const auto& value : manifest.value("secrets").toArray()) {
        const auto object = value.toObject();
        AutomationSecret secret;
        secret.key = object.value("key").toString();
        secret.label = object.value("label").toString(secret.key);
        secret.environment = object.value("environment").toString();
        if (!aliases.remove(secret.key) || !reserveName(secret.environment) ||
            (object.contains("required") && !object.value("required").isBool()))
            return false;
        secret.required = object.value("required").toBool(true);
        script.secrets.append(secret);
    }
    return aliases.isEmpty();
}

std::expected<QVector<AutomationScript>, QString> legacyCommands(const QJsonObject& manifest, const QDir& directory,
                                                                 bool official)
{
    const auto scopeError =
        QCoreApplication::translate("AutomationService", "A version 2 manifest with a valid task scope is required.");
    if (manifest.value("apiVersion") != QJsonValue(AutomationProtocol::version))
        return std::unexpected(scopeError);
    const bool multiple = manifest.contains("scripts");
    const auto entries = multiple ? manifest.value("scripts").toArray() : QJsonArray{manifest};
    if (entries.isEmpty())
        return std::unexpected(packageError());

    QVector<AutomationScript> scripts;
    for (const auto& value : entries) {
        const auto object = value.toObject();
        const auto id = object.value("id").toString();
        const auto entry = object.value("entry").toString();
        if (((multiple || object.contains("id")) && !validId(id)) || !validKey(object.value("name").toString()) ||
            !packageFile(directory, entry))
            return std::unexpected(packageError());
        const auto task = AutomationProtocol::parseTaskSpec(object.value("task").toObject());
        if (!task)
            return std::unexpected(task.error());

        AutomationScript script;
        script.id =
            QStringLiteral("%1:%2:%3")
                .arg(official ? "official" : "custom", directory.dirName(), multiple ? id : QStringLiteral("single"));
        script.name = object.value("name").toString(directory.dirName());
        script.description = object.value("description").toString(manifest.value("description").toString());
        script.entryPath = entry;
        script.task = *task;
        if (!parseBindings(object, script))
            return std::unexpected(QCoreApplication::translate(
                "AutomationService", "Invalid parameters, secret aliases or environment variables."));
        scripts.append(std::move(script));
    }
    return scripts;
}

} // namespace

std::expected<QVector<AutomationScript>, QString> parsePackage(const QDir& directory, bool official, int directoryIndex)
{
    const auto bytes = manifestBytes(directory);
    if (!bytes)
        return std::unexpected(bytes.error());
    const auto manifest = BoundedJsonIo::parse(*bytes, manifestLimits, packageError());
    if (!manifest || !validId(directory.dirName()) || !validKey(manifest->value("name").toString()))
        return std::unexpected(packageError());
    auto scripts = manifest->value("apiVersion") == QJsonValue(AutomationProtocol::commandVersion)
                       ? AutomationCommand::parse(*manifest)
                       : legacyCommands(*manifest, directory, official);
    if (!scripts)
        return scripts;
    const auto manifestHash = QCryptographicHash::hash(*bytes, QCryptographicHash::Sha256);
    auto remaining = maxPackageBytes;
    int index = 0;
    for (auto& script : *scripts) {
        script.directoryName = manifest->value("name").toString();
        script.directoryPath = directory.absolutePath();
        script.entryPath = directory.absoluteFilePath(script.entryPath);
        script.official = official;
        script.directoryOrder = directoryIndex;
        script.scriptOrder = index++;
        script.packageFingerprint = fingerprint(script, manifestHash, remaining);
        if (script.packageFingerprint.isEmpty())
            return std::unexpected(packageError());
    }
    return scripts;
}

QString packageError()
{
    return QCoreApplication::translate(
        "AutomationService",
        "Invalid or changed script package. Check its manifest, IDs and local files, then refresh scripts.");
}

bool isCurrent(const AutomationScript& script)
{
    if (script.packageFingerprint.isEmpty())
        return false;
    const auto bytes = manifestBytes(QDir(script.directoryPath));
    auto remaining = maxPackageBytes;
    return bytes && fingerprint(script, QCryptographicHash::hash(*bytes, QCryptographicHash::Sha256), remaining) ==
                        script.packageFingerprint;
}

QVector<AutomationScript> discover(const QStringList& roots, QStringList* warnings)
{
    QVector<AutomationScript> scripts;
    QSet<QString> ids, duplicates;
    for (const auto& rootPath : roots) {
        const QDir root(rootPath);
        const auto packages = root.entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name);
        int directoryIndex = 0;
        for (const auto& info : packages) {
            const QDir directory(info.absoluteFilePath());
            const QFileInfo manifest(directory.filePath("script.json"));
            if (!manifest.exists() && !link(manifest))
                continue;
            const auto package = parsePackage(directory, root.dirName() == "official", directoryIndex++);
            if (!package) {
                if (warnings)
                    warnings->append(
                        QCoreApplication::translate("AutomationService", "Skipped automation script directory %1: %2")
                            .arg(info.fileName(), package.error()));
                continue;
            }
            for (const auto& script : *package) {
                if (ids.contains(script.id)) {
                    if (warnings && !duplicates.contains(script.id))
                        warnings->append(QCoreApplication::translate(
                                             "AutomationService",
                                             "Duplicate automation ID %1. All commands with this ID were skipped.")
                                             .arg(script.id));
                    duplicates.insert(script.id);
                }
                ids.insert(script.id);
                scripts.append(script);
            }
        }
    }
    scripts.removeIf([&](const auto& script) { return duplicates.contains(script.id); });
    std::sort(scripts.begin(), scripts.end(), [](const AutomationScript& lhs, const AutomationScript& rhs) {
        if (lhs.official != rhs.official)
            return lhs.official;
        const int cmp = QString::localeAwareCompare(lhs.directoryName, rhs.directoryName);
        return cmp != 0 ? cmp < 0 : lhs.scriptOrder < rhs.scriptOrder;
    });
    return scripts;
}

} // namespace labelqt::services::AutomationManifestParser
