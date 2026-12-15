#include "ProjectCreationService.h"
#include "core/ImageNameOrder.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <algorithm>

namespace labelqt::services {

QStringList ProjectCreationService::defaultGroups()
{
    return {QCoreApplication::translate("MainWindow", "Dialogue"),
            QCoreApplication::translate("MainWindow", "Outside text")};
}

QStringList ProjectCreationService::supportedImageNameFilters()
{
    QStringList filters;
    for (const auto& format : QImageReader::supportedImageFormats()) {
        filters.append("*." + QString::fromLatin1(format).toLower());
        filters.append("*." + QString::fromLatin1(format).toUpper());
    }
    filters.removeDuplicates();
    filters.sort(Qt::CaseInsensitive);
    return filters;
}

core::Project ProjectCreationService::fromImages(const QString& projectPath, const QStringList& relativeNames,
                                                 const QStringList& groups, const QString& sourceName)
{
    core::Project project;
    project.setFilePath(projectPath);
    project.setSourceName(sourceName);
    project.setGroups(groups);
    const QDir directory(QFileInfo(projectPath).absolutePath());
    for (const auto& name : relativeNames)
        project.images().append(core::ImageEntry{name, directory.filePath(name), {}});
    return project;
}

void ProjectCreationService::sortImageNames(QStringList& names)
{
    std::sort(names.begin(), names.end(), core::imageNameLess);
}

} // namespace labelqt::services
