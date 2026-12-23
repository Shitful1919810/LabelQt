#include "services/project/ProjectRecoveryService.h"
#include "services/io/ProjectFileTransaction.h"

#include "core/AtomicFileWriter.h"
#include "core/LabelPlusDocument.h"
#include "services/io/BoundedJsonIo.h"
#include "services/io/FileRenameTransaction.h"
#include "services/io/FileRevision.h"
#include "services/project/ProjectLocationService.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <algorithm>
#include <exception>
#include <optional>

namespace labelqt::services {
namespace {
QString invalidBackup()
{
    return QCoreApplication::translate("ProjectRecoveryService", "The backup cannot be verified.");
}

bool validBackupRecord(const QJsonObject& record)
{
    return BoundedJsonIo::isInteger(record.value("version"), 1, 1) && record.value("automatic").isBool() &&
           !record.value("project").toString().isEmpty() && !record.value("snapshot").toString().isEmpty() &&
           QDateTime::fromString(record.value("created").toString(), Qt::ISODateWithMs).isValid() &&
           BoundedJsonIo::isDigest(record.value("sha256"));
}

// Each journal row owns one temporary path. A source may also be another row's target.
// Track physical slots, not unique digests: repeated blank pages are independent files.
struct RecoveryMove {
    QString current, temporary, destination;
};

std::optional<QVector<RecoveryMove>> locateImages(const FileRenameTransaction::RecoveryRecord& record,
                                                  const QString& recordPath, bool complete)
{
    QSet<QString> paths;
    QHash<QString, qsizetype> owners;
    QVector<RecoveryMove> moves;
    for (const auto& item : record.moves) {
        for (const auto& path : {item.source, item.target, item.temporary}) {
            if (path == record.projectPath || path == recordPath || QFileInfo(path).isSymLink())
                return std::nullopt;
            paths.insert(path);
        }
        const auto& destination = complete ? item.target : item.source;
        owners.insert(destination, moves.size());
        moves.append({{}, item.temporary, destination});
    }

    QHash<QString, QByteArray> available;
    for (const auto& path : std::as_const(paths)) {
        const auto state = FileRevision::read(path);
        if (!state)
            return std::nullopt;
        if (state->exists)
            available.insert(path, state->sha256);
    }
    if (available.size() != moves.size())
        return std::nullopt;

    // First reserve occupied temporary slots. If a desired slot is absent or has the
    // wrong content, its row must use the opposite endpoint. Propagate along chains.
    QList<qsizetype> pending;
    for (qsizetype i = 0; i < moves.size(); ++i) {
        auto& move = moves[i];
        const auto& digest = record.moves.at(i).digest;
        if (available.contains(move.temporary)) {
            if (available.take(move.temporary) != digest)
                return std::nullopt;
            move.current = move.temporary;
        }
        else if (available.value(move.destination) != digest) {
            pending.append(i);
        }
    }
    while (!pending.isEmpty()) {
        const auto i = pending.takeLast();
        if (!moves.at(i).current.isEmpty())
            continue;
        const auto& item = record.moves.at(i);
        const auto& opposite = complete ? item.source : item.target;
        if (available.take(opposite) != item.digest)
            return std::nullopt;
        moves[i].current = opposite;
        const auto owner = owners.constFind(opposite);
        if (owner != owners.cend())
            pending.append(owner.value());
    }

    // Remaining rows already match their distinct destinations, including equal-content cycles.
    for (qsizetype i = 0; i < moves.size(); ++i) {
        auto& move = moves[i];
        if (move.current.isEmpty()) {
            if (available.take(move.destination) != record.moves.at(i).digest)
                return std::nullopt;
            move.current = move.destination;
        }
    }
    return moves;
}
} // namespace

QString ProjectRecoveryService::backupDirectory(const QString& projectPath,
                                                const labelqt::core::AppPreferences& preferences)
{
    return QDir(QFileInfo(projectPath).absolutePath())
        .absoluteFilePath(preferences.backupPath().isEmpty() ? QStringLiteral("bak") : preferences.backupPath());
}

std::expected<void, QString> ProjectRecoveryService::writeBackup(const labelqt::core::Project& project,
                                                                 const QString& path, bool automatic)
{
    try {
        const auto output = ProjectLocationService::forOutput(project, path);
        const auto bytes = labelqt::core::LabelPlusDocument::serialize(output).toUtf8();
        const QJsonObject record{
            {"version", 1},
            {"automatic", automatic},
            {"project", QFileInfo(project.filePath()).absoluteFilePath()},
            {"snapshot", QFileInfo(path).absoluteFilePath()},
            {"created", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)},
            {"sha256", QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())}};
        const auto recordPath = path + QStringLiteral(".labelqt-backup.json");
        const auto recordBytes = BoundedJsonIo::encode(record, BoundedJsonIo::Backup, invalidBackup());
        if (bytes.size() > BoundedJsonIo::SnapshotBytes || !validBackupRecord(record) || !recordBytes ||
            !BoundedJsonIo::writableFile(path, true) || !BoundedJsonIo::writableFile(recordPath, true))
            return std::unexpected(invalidBackup());
        const auto written = labelqt::core::AtomicFileWriter::writeNew(path, bytes);
        if (!written)
            return written;
        return labelqt::core::AtomicFileWriter::writeNew(recordPath, *recordBytes);
    }
    catch (const std::exception& error) {
        return std::unexpected(QString::fromUtf8(error.what()));
    }
}

std::expected<QString, QString>
ProjectRecoveryService::preserveLocalEdits(const labelqt::core::Project& project,
                                           const labelqt::core::AppPreferences& preferences)
{
    const QDir directory(backupDirectory(project.filePath(), preferences));
    if (!QDir().mkpath(directory.absolutePath()))
        return std::unexpected(
            QCoreApplication::translate("ProjectRecoveryService", "Could not create backup directory: %1")
                .arg(directory.absolutePath()));
    const auto path = directory.filePath(
        QStringLiteral("before-reload-%1.txt").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)));
    const auto written = writeBackup(project, path);
    if (!written)
        return std::unexpected(written.error());
    return path;
}

QVector<ProjectRecoveryEntry> ProjectRecoveryService::entries(const QString& projectPath,
                                                              const labelqt::core::AppPreferences& preferences)
{
    QVector<ProjectRecoveryEntry> result;
    if (projectPath.isEmpty())
        return result;
    const auto project = QFileInfo(projectPath).absoluteFilePath();
    const auto previousPath = ProjectFileTransaction::previousVersionPath(projectPath);
    const auto previous = BoundedJsonIo::readBytes(previousPath, BoundedJsonIo::SnapshotBytes, invalidBackup());
    if (previous)
        result.append({ProjectRecoveryEntry::Kind::Backup, previousPath, project, previousPath,
                       QFileInfo(previousPath).lastModified(),
                       QCryptographicHash::hash(*previous, QCryptographicHash::Sha256), false, true});
    const auto append = [&](const QFileInfo& info, ProjectRecoveryEntry::Kind kind) {
        if (kind == ProjectRecoveryEntry::Kind::Rename) {
            const auto record = recoveryDetails(info.absoluteFilePath());
            if (record && !record->projectPath.isEmpty() &&
                QFileInfo(record->projectPath).absoluteFilePath() != project)
                return;
            // Keep damaged mappings discoverable, but never enable automatic recovery for them.
            result.append({kind, info.absoluteFilePath(), project, {}, info.lastModified(), {}, false});
            return;
        }
        const auto loaded = BoundedJsonIo::read(info.absoluteFilePath(), BoundedJsonIo::Backup, invalidBackup());
        if (!loaded || !validBackupRecord(*loaded))
            return;
        const auto& object = *loaded;
        const auto owner = object.value("project").toString();
        if (!owner.isEmpty() && QFileInfo(owner).absoluteFilePath() != project)
            return;
        result.append(
            {kind, info.absoluteFilePath(), owner.isEmpty() ? project : owner, object.value("snapshot").toString(),
             QDateTime::fromString(object.value("created").toString(), Qt::ISODateWithMs),
             QByteArray::fromHex(object.value("sha256").toString().toLatin1()), object.value("automatic").toBool()});
        if (!result.last().created.isValid())
            result.last().created = info.lastModified();
    };
    for (const auto& info : QDir(backupDirectory(projectPath, preferences))
                                .entryInfoList({QStringLiteral("*.labelqt-backup.json")}, QDir::Files))
        append(info, ProjectRecoveryEntry::Kind::Backup);
    for (const auto& info : QFileInfo(projectPath)
                                .dir()
                                .entryInfoList({QStringLiteral(".labelqt-rename-*.json")},
                                               QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot))
        append(info, ProjectRecoveryEntry::Kind::Rename);
    std::sort(result.begin(), result.end(),
              [](const auto& left, const auto& right) { return left.created > right.created; });
    return result;
}

std::expected<labelqt::core::Project, QString> ProjectRecoveryService::preview(const ProjectRecoveryEntry& entry)
{
    if (entry.kind != ProjectRecoveryEntry::Kind::Backup)
        return std::unexpected(
            QCoreApplication::translate("ProjectRecoveryService", "This record requires file recovery."));
    const auto bytes = BoundedJsonIo::readBytes(entry.snapshotPath, BoundedJsonIo::SnapshotBytes, invalidBackup());
    if (!bytes || entry.digest.size() != 32 ||
        QCryptographicHash::hash(*bytes, QCryptographicHash::Sha256) != entry.digest)
        return std::unexpected(QCoreApplication::translate("ProjectRecoveryService", "The backup cannot be verified."));
    try {
        return labelqt::core::LabelPlusDocument::readFromBytes(*bytes, entry.snapshotPath).project;
    }
    catch (const std::exception& error) {
        return std::unexpected(QString::fromUtf8(error.what()));
    }
}

std::expected<void, QString> ProjectRecoveryService::restoreCopy(const ProjectRecoveryEntry& entry,
                                                                 const QString& target)
{
    if (!BoundedJsonIo::writableFile(target, true) ||
        QFileInfo(target).absoluteFilePath() == QFileInfo(entry.projectPath).absoluteFilePath())
        return std::unexpected(
            QCoreApplication::translate("ProjectRecoveryService", "Choose a new file for the recovered copy."));
    const auto snapshot = preview(entry);
    if (!snapshot)
        return std::unexpected(snapshot.error());
    try {
        const auto output = ProjectLocationService::forOutput(*snapshot, target);
        const auto bytes = labelqt::core::LabelPlusDocument::serialize(output).toUtf8();
        if (bytes.size() > BoundedJsonIo::SnapshotBytes)
            return std::unexpected(invalidBackup());
        return labelqt::core::AtomicFileWriter::writeNew(target, bytes);
    }
    catch (const std::exception& error) {
        return std::unexpected(QString::fromUtf8(error.what()));
    }
}

bool ProjectRecoveryService::hasNewerRecovery(const QString& projectPath,
                                              const labelqt::core::AppPreferences& preferences)
{
    const QFileInfo original(projectPath);
    const auto disk = FileRevision::read(projectPath);
    for (const auto& entry : entries(projectPath, preferences)) {
        if (entry.kind == ProjectRecoveryEntry::Kind::Rename)
            return true;
        if (!original.exists() || entry.created > original.lastModified()) {
            const auto snapshot = preview(entry);
            if (!snapshot)
                continue;
            try {
                const auto output = ProjectLocationService::forOutput(*snapshot, projectPath);
                const auto restoredDigest = QCryptographicHash::hash(
                    labelqt::core::LabelPlusDocument::serialize(output).toUtf8(), QCryptographicHash::Sha256);
                if (!disk || restoredDigest != disk->sha256)
                    return true;
            }
            catch (const std::exception&) {
                // A readable snapshot may exceed serialization budgets after metadata regeneration.
                // Keep it discoverable for manual recovery without interrupting project opening.
            }
        }
    }
    return false;
}

void ProjectRecoveryService::pruneAutomaticBackups(const QString& projectPath,
                                                   const labelqt::core::AppPreferences& preferences)
{
    const int maximum = preferences.backupMaximumCount();
    if (maximum <= 0 || !FileRenameTransaction::checkRecoveryDirectory(QFileInfo(projectPath).absolutePath()))
        return;
    const auto directory = QDir(backupDirectory(projectPath, preferences)).canonicalPath();
    int retained = 0;
    for (const auto& entry : entries(projectPath, preferences)) {
        if (entry.kind != ProjectRecoveryEntry::Kind::Backup || !entry.automatic)
            continue;
        if (++retained <= maximum)
            continue;
        const QFileInfo snapshot(entry.snapshotPath), record(entry.recordPath);
        if (snapshot.isSymLink() || record.isSymLink() || !snapshot.isFile() ||
            snapshot.dir().canonicalPath() != directory || record.dir().canonicalPath() != directory ||
            entry.recordPath != entry.snapshotPath + QStringLiteral(".labelqt-backup.json"))
            continue;
        const auto bytes = BoundedJsonIo::readBytes(entry.snapshotPath, BoundedJsonIo::SnapshotBytes, invalidBackup());
        if (!bytes || QCryptographicHash::hash(*bytes, QCryptographicHash::Sha256) != entry.digest)
            continue;
        if (QFile::remove(entry.snapshotPath))
            QFile::remove(entry.recordPath);
    }
}

std::expected<FileRenameTransaction::RecoveryRecord, QString>
ProjectRecoveryService::recoveryDetails(const QString& recordPath)
{
    return FileRenameTransaction::readRecoveryRecord(recordPath);
}

std::expected<void, QString> ProjectRecoveryService::recoverFiles(const QString& recordPath, bool complete)
{
    try {
        const auto unsafe = []() -> std::expected<void, QString> {
            return std::unexpected(QCoreApplication::translate(
                "ProjectRecoveryService",
                "Recovery is ambiguous or files have changed. No automatic recovery is possible."));
        };
        const auto initialRecord = recoveryDetails(recordPath);
        if (!initialRecord || !initialRecord->canRecover)
            return unsafe();
        const QString& project = initialRecord->projectPath;
        if (QFileInfo(project).isSymLink() || !QFileInfo(project).isFile())
            return unsafe();
        ProjectFileTransaction transaction(project, ProjectFileTransaction::Purpose::RecoverRename);
        QStringList directories{QFileInfo(recordPath).absolutePath()};
        for (const auto& move : initialRecord->moves)
            for (const auto& path : {move.source, move.target, move.temporary})
                directories.append(QFileInfo(path).absolutePath());
        RenameDirectoryLocks directoryLocks;
        const auto locked = directoryLocks.acquire(directories);
        if (!locked)
            return locked;
        const auto record = recoveryDetails(recordPath);
        if (!record || !record->canRecover || record->projectPath != project ||
            record->before != initialRecord->before || record->after != initialRecord->after ||
            record->moves != initialRecord->moves)
            return unsafe();
        const auto& before = record->before;
        const auto& after = record->after;
        const auto revision = FileRevision::read(project);
        if (!revision || !revision->exists ||
            (revision->sha256 != QCryptographicHash::hash(before, QCryptographicHash::Sha256) &&
             revision->sha256 != QCryptographicHash::hash(after, QCryptographicHash::Sha256)))
            return unsafe();

        auto moves = locateImages(*record, recordPath, complete);
        if (!moves)
            return unsafe();
        for (auto& move : *moves) {
            if (move.current != move.destination && move.current != move.temporary) {
                if (!QFile::rename(move.current, move.temporary))
                    return std::unexpected(QCoreApplication::translate(
                        "ProjectRecoveryService", "Recovery stopped. Keep the recovery record and temporary files."));
                move.current = move.temporary;
            }
        }
        for (const auto& move : std::as_const(*moves)) {
            if (move.current != move.destination && !QFile::rename(move.temporary, move.destination))
                return std::unexpected(QCoreApplication::translate(
                    "ProjectRecoveryService", "Recovery stopped. Keep the recovery record and temporary files."));
        }
        (void)transaction.write(complete ? after : before, *revision);
        if (!QFile::remove(recordPath))
            return std::unexpected(QCoreApplication::translate(
                "ProjectRecoveryService", "Files recovered, but the recovery record could not be removed."));
        return {};
    }
    catch (const std::exception& error) {
        return std::unexpected(QString::fromUtf8(error.what()));
    }
}

} // namespace labelqt::services
