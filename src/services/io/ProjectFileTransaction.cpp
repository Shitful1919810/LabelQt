#include "services/io/ProjectFileTransaction.h"
#include "core/AtomicFileWriter.h"
#include "core/LabelPlusDocument.h"
#include "core/ProjectMetadataService.h"
#include "services/io/FileRenameTransaction.h"
#include "services/proofread/ReviewRoundService.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QSaveFile>
#include <utility>

namespace labelqt::services {
namespace {
const auto lockSuffix = QStringLiteral(".labelqt-write.lock");
const auto backupSuffix = QStringLiteral(".labelqt-previous");

QString canonicalTarget(const QString& path)
{
    const QFileInfo info(path);
    if (info.exists())
        return info.canonicalFilePath();
    const auto parent = info.dir().canonicalPath();
    return parent.isEmpty() ? info.absoluteFilePath() : QDir(parent).filePath(info.fileName());
}

FileRevision checkedRevision(const QString& path, const FileRevision& expected)
{
    const auto current = FileRevision::read(path);
    if (!current)
        throw std::runtime_error(current.error().toStdString());
    if (!current->sameContent(expected))
        throw ProjectFileConflict(*current);
    return *current;
}
} // namespace

ProjectFileConflict::ProjectFileConflict(FileRevision diskRevision)
    : std::runtime_error(
          QCoreApplication::translate("ProjectController", "The project was changed on disk.").toStdString()),
      revision(std::move(diskRevision))
{
}

QString ProjectFileTransaction::lockPath(const QString& path)
{
    return canonicalTarget(path) + lockSuffix;
}

bool ProjectFileTransaction::sameTarget(const QString& left, const QString& right)
{
    return !left.isEmpty() && !right.isEmpty() && canonicalTarget(left) == canonicalTarget(right);
}

QString ProjectFileTransaction::previousVersionPath(const QString& path)
{
    return canonicalTarget(path) + backupSuffix;
}

ProjectFileTransaction::ProjectFileTransaction(const QString& path) : ProjectFileTransaction(path, Purpose::Write) {}

ProjectFileTransaction::ProjectFileTransaction(const QString& path, Purpose purpose)
    : m_path(canonicalTarget(path)), m_lock(m_path + lockSuffix)
{
    const QFileInfo info(path);
    if (path.isEmpty() || m_path.isEmpty() || (info.exists() && !info.isFile()) || (info.isSymLink() && !info.exists()))
        throw std::runtime_error(
            QCoreApplication::translate("AtomicFileWriter", "Not a regular file: %1").arg(path).toStdString());
    if (!m_lock.tryLock(0))
        throw std::runtime_error(
            QCoreApplication::translate("ProjectFileTransaction", "Could not lock the project for writing: %1")
                .arg(path)
                .toStdString());
    // Check once under the lock: a rename creates its own journal before the final write.
    if (purpose == Purpose::Write) {
        const auto check = [](const QString& directory) {
            const auto result = FileRenameTransaction::checkRecoveryDirectory(directory);
            if (!result)
                throw std::runtime_error(result.error().toStdString());
        };
        check(QFileInfo(m_path).absolutePath());
        if (info.isSymLink() && info.absolutePath() != QFileInfo(m_path).absolutePath())
            check(info.absolutePath());
    }
}

void ProjectFileTransaction::validateImagePaths(const QString& projectPath, const QStringList& paths)
{
    const QFileInfo target(canonicalTarget(projectPath));
    const auto directory = target.absoluteDir();
    const auto name = target.fileName();
    const QStringList reserved{name, name + lockSuffix, name + backupSuffix};
    for (const auto& path : paths) {
        const auto relative = directory.relativeFilePath(path);
        if (reserved.contains(relative.section('/', 0, 0), Qt::CaseInsensitive))
            throw std::runtime_error(
                QCoreApplication::translate("ProjectFileTransaction", "Image path conflicts with project storage: %1")
                    .arg(path)
                    .toStdString());
    }
}

FileRevision ProjectFileTransaction::writeProject(const core::Project& project, const FileRevision& expected)
{
    const QDir base = QFileInfo(project.filePath()).absoluteDir();
    QStringList paths;
    for (const auto& image : project.images())
        paths.append(image.path.isEmpty() ? base.absoluteFilePath(image.name)
                                          : QFileInfo(image.path).absoluteFilePath());
    const auto round =
        core::ProjectMetadataService::metadataObject(project.commentLines()).value("proofreading").toObject();
    for (const auto& path : ReviewRoundService::imageReferences(round))
        paths.append(QDir::cleanPath(base.absoluteFilePath(path)));
    validateImagePaths(m_path, paths);
    return write(core::LabelPlusDocument::serialize(project).toUtf8(), expected);
}

FileRevision ProjectFileTransaction::write(const QByteArray& bytes, const FileRevision& expected)
{
    const auto current = checkedRevision(m_path, expected);
    const auto digest = QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
    // A no-op save (including the pre-rename checkpoint) must not rotate away the previous revision.
    if (current.exists && current.sha256 == digest)
        return current;
    if (!expected.exists) {
        const auto result = labelqt::core::AtomicFileWriter::writeNew(m_path, bytes);
        if (!result)
            throw std::runtime_error(result.error().toStdString());
    }
    else {
        QSaveFile output(m_path);
        output.setDirectWriteFallback(false);
        if (!output.open(QIODevice::WriteOnly) || output.write(bytes) != bytes.size() || !output.flush())
            throw std::runtime_error(output.errorString().toStdString());

        // Keep the previous disk version independently of autosave settings. Validate what was copied.
        const auto backupPath = previousVersionPath(m_path);
        if (QFileInfo(backupPath).isSymLink())
            throw std::runtime_error(QCoreApplication::translate("AtomicFileWriter", "Not a regular file: %1")
                                         .arg(backupPath)
                                         .toStdString());
        QFile input(m_path);
        QSaveFile backup(backupPath);
        backup.setDirectWriteFallback(false);
        if (!input.open(QIODevice::ReadOnly) || !backup.open(QIODevice::WriteOnly))
            throw std::runtime_error((!input.isOpen() ? input.errorString() : backup.errorString()).toStdString());
        QCryptographicHash hash(QCryptographicHash::Sha256);
        while (!input.atEnd()) {
            const auto block = input.read(65536);
            if (input.error() != QFileDevice::NoError || (block.isEmpty() && !input.atEnd()))
                throw std::runtime_error(input.errorString().toStdString());
            hash.addData(block);
            if (backup.write(block) != block.size())
                throw std::runtime_error(backup.errorString().toStdString());
        }
        input.close();
        if (hash.result() != expected.sha256)
            throw ProjectFileConflict({true, hash.result(), {}});
        if (!backup.commit())
            throw std::runtime_error(backup.errorString().toStdString());
        checkedRevision(m_path, expected);
        if (!output.commit())
            throw std::runtime_error(output.errorString().toStdString());
    }
    return {true, digest, QFileInfo(m_path).lastModified()};
}

} // namespace labelqt::services
