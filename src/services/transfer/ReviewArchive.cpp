#include "ReviewArchive.h"
#include "TransferSupport.h"
#include <QDir>
#include <QTemporaryDir>
#include <utility>

namespace labelqt::services {
std::expected<ReviewArchive, QString> ReviewArchive::unpack(const QTemporaryDir& stage, const QString& path,
                                                            const QString& displayName, const TransferLimits& limits,
                                                            Use use, const std::atomic_bool* cancel)
{
    using namespace transfer;
    try {
        checkLimits(limits);
        checkCanceled(cancel);
        require(stage.isValid(), ioError(path));
        const auto input = stageInput(stage, path, displayName, limits, cancel);
        require(input.format.has_value(), tr("Choose an archive containing supported images."));
        const auto extracted = stage.filePath("extracted");
        makeDirectory(extracted);
        const auto files = extractArchive(input.input, extracted, *input.format, limits, cancel);
        auto inventory = ReviewInventory::discover(extracted, files, limits, cancel, use != Use::TemporaryResult);
        require(!inventory.images.isEmpty(), tr("Choose an archive containing supported images."));

        // Publish an allowlist, not the extraction directory.
        const auto keep = [&](const QString& name) {
            checkCanceled(cancel);
            const auto destination = stage.filePath("pack/images/" + name);
            makeDirectory(QFileInfo(destination).absolutePath());
            require(QFile::rename(QDir(extracted).filePath(name), destination), ioError(destination));
        };
        for (const auto& name : std::as_const(inventory.images))
            keep(name);
        if (use == Use::StoredPack) {
            for (const auto& layer : std::as_const(inventory.layers))
                keep(layer.name);
        }
        require(QFile::remove(input.input) && QDir(extracted).removeRecursively(), ioError(extracted));
        const auto key = QString::fromLatin1(input.hash.toHex());
        const auto title = input.title.isEmpty() ? key.left(12) : input.title.simplified().left(200);
        require(!title.isEmpty(), ioError(path));
        return ReviewArchive{std::move(inventory), title, key};
    }
    catch (const std::exception& error) {
        return std::unexpected(QString::fromUtf8(error.what()));
    }
}

ReviewSource::Result ReviewArchive::open(const QString& path, const ReviewSource::Cancel& cancel, bool withLabels)
{
    const auto temp = QDir(QDir::tempPath()).canonicalPath();
    if (temp.isEmpty())
        return std::unexpected(transfer::ioError(QDir::tempPath()));
    auto stage = std::make_shared<QTemporaryDir>(QDir(temp).filePath("labelqt-review-XXXXXX"));
    auto archive =
        unpack(*stage, path, {}, {}, withLabels ? Use::TemporaryOriginal : Use::TemporaryResult, cancel.get());
    if (!archive)
        return std::unexpected(archive.error());
    auto source =
        ReviewSource::fromInventory(stage->filePath("pack/images"), std::move(archive->inventory), cancel, stage);
    if (source)
        source->title = archive->title;
    return source;
}
} // namespace labelqt::services
