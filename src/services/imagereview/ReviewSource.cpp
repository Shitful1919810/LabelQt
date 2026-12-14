#include "ReviewSource.h"
#include "services/io/FileRevision.h"
#include "services/project/ProjectCreationService.h"
#include "services/transfer/TransferSupport.h"
#include <QDirIterator>
#include <QFileInfo>
#include <QImageIOHandler>
#include <QImageReader>
#include <algorithm>

namespace labelqt::services {
namespace {
QString invalid()
{
    return ReviewSource::tr("Choose a readable source with 1 to 10000 images.");
}

ReviewSource::Result inspect(ReviewSource source, const ReviewSource::Cancel& cancel)
{
    if (source.pages.isEmpty() || source.pages.size() > ReviewSource::limit)
        return std::unexpected(invalid());
    for (auto& page : source.pages) {
        if (cancel->load())
            return std::unexpected(QString{});
        if (!ReviewPage::portableName(page.name))
            return std::unexpected(invalid());
        const QFileInfo file(page.path);
        if (!file.isFile() || file.isSymLink() || file.size() > 512LL * 1024 * 1024)
            continue;
        QImageReader reader(page.path);
        if (!reader.canRead() || reader.size().isEmpty())
            continue;
        const auto revision = FileRevision::read(page.path);
        if (!revision || !revision->exists)
            continue;
        page.digest = revision->sha256;
        page.size = reader.size();
        if (reader.transformation().testFlag(QImageIOHandler::TransformationRotate90))
            page.size.transpose();
    }
    return source;
}

} // namespace

bool ReviewPage::portableName(const QString& name)
{
    if (name.isEmpty() || name.size() > 4096 || name.contains(':') || name.contains('\\') || !name.isValidUtf16() ||
        std::ranges::any_of(name, [](QChar c) { return c.category() == QChar::Other_Control; }))
        return false;
    for (const auto& part : name.split('/'))
        if (part.isEmpty() || part == "." || part == "..")
            return false;
    return true;
}

ReviewSource::Result ReviewSource::fromInventory(const QString& path, ReviewInventory inventory, const Cancel& cancel,
                                                 const std::shared_ptr<QTemporaryDir>& storage)
{
    const QDir base(path);
    ReviewSource source;
    source.title = base.dirName();
    source.layers = std::move(inventory.layers);
    for (const auto& name : std::as_const(inventory.images))
        source.pages.append({name, base.absoluteFilePath(name), {}, {}, storage});
    return inspect(std::move(source), cancel);
}

QStringList ReviewSource::names() const
{
    QStringList result;
    result.reserve(pages.size());
    for (const auto& page : pages)
        result.append(page.name);
    return result;
}

ReviewSource::Result ReviewSource::files(QStringList files, const Cancel& cancel)
{
    if (files.isEmpty() || files.size() > limit)
        return std::unexpected(invalid());
    const QDir base = QFileInfo(files.first()).absoluteDir();
    QStringList names;
    for (const auto& file : files) {
        const QFileInfo info(file);
        if (info.absoluteDir() != base || info.fileName().isEmpty() || info.isSymLink())
            return std::unexpected(invalid());
        names.append(info.fileName());
    }
    names.removeDuplicates();
    ProjectCreationService::sortImageNames(names);
    auto source = fromInventory(base.absolutePath(), {std::move(names), {}}, cancel);
    if (source && source->pages.size() == 1) {
        source->singleFile = true;
        source->title = source->pages.first().name;
    }
    return source;
}

ReviewSource::Result ReviewSource::directory(const QString& path, const Cancel& cancel, bool withLabels)
{
    if (path.isEmpty() || !QFileInfo(path).isDir() || QFileInfo(path).isSymLink())
        return std::unexpected(invalid());
    QDir base(path);
    QStringList names;
    QDirIterator entries(path, QDir::Files | QDir::Dirs | QDir::Hidden | QDir::NoDotAndDotDot,
                         QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        entries.next();
        auto info = entries.fileInfo();
        if (cancel->load() || info.isSymLink() || !info.isReadable())
            return std::unexpected(invalid());
        if (info.isFile())
            names.append(base.relativeFilePath(info.absoluteFilePath()));
        if (names.size() > limit)
            return std::unexpected(invalid());
    }
    try {
        return fromInventory(path, ReviewInventory::discover(path, names, {}, cancel.get(), withLabels), cancel);
    }
    catch (const std::exception& error) {
        return std::unexpected(QString::fromUtf8(error.what()));
    }
}

ReviewSource::Result ReviewSource::project(const core::Project& project, int initial, const Cancel& cancel)
{
    if (project.images().size() > limit)
        return std::unexpected(invalid());
    ReviewSource source;
    source.title = QFileInfo(project.filePath()).fileName();
    ReviewLabelLayer layer{source.title, project.groups(), {}};
    source.initial = initial;
    for (const auto& page : project.images()) {
        if (cancel->load())
            return std::unexpected(QString{});
        QString name = QDir::fromNativeSeparators(page.name);
        if (!ReviewPage::portableName(name))
            name = QString::number(source.pages.size() + 1) + "/" + QFileInfo(page.path).fileName();
        layer.pages.insert(static_cast<int>(source.pages.size()), page.labels);
        source.pages.append({name, page.path, {}, {}, {}});
    }
    source.layers.append(std::move(layer));
    return inspect(std::move(source), cancel);
}
} // namespace labelqt::services
