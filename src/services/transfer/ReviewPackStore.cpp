#include "ReviewPackStore.h"
#include "ReviewArchive.h"
#include "TransferSupport.h"
#include <QDir>
#include <QRegularExpression>

namespace labelqt::services {
namespace {
using namespace transfer;

QString packRoot(const QString& root, bool create)
{
    auto base = QDir(privateRoot(root, create)).filePath("review-images");
    noLinks(base);
    if (create)
        makeDirectory(base);
    return base;
}

ReviewPack readPack(const QString& base, const QString& key)
{
    static const QRegularExpression safeKey(QStringLiteral("^[0-9a-f]{64}$"));
    require(safeKey.match(key).hasMatch(), ioError(base));
    const QDir pack(QDir(base).filePath(key));
    const auto directory = pack.filePath("images");
    noLinks(directory);
    const auto title = QString::fromUtf8(readBounded(pack.filePath("title"), 1024));
    require(!title.isEmpty() && QFileInfo(directory).isDir(), ioError(directory));
    return {key, title, directory};
}
} // namespace

std::expected<void, QString> ReviewPackStore::importPack(const QString& root, const QString& path,
                                                         const QString& displayName, const TransferLimits& limits)
{
    try {
        const auto base = packRoot(root, true);
        QTemporaryDir stage(QDir(root).filePath(".staging-import-XXXXXX"));
        const auto pack = ReviewArchive::unpack(stage, path, displayName, limits, ReviewArchive::Use::StoredPack);
        if (!pack)
            return std::unexpected(pack.error());
        const auto target = QDir(base).filePath(pack->key);
        if (QFileInfo::exists(target)) {
            readPack(base, pack->key);
            return {};
        }
        writeFile(stage.filePath("pack/title"), pack->title.toUtf8());
        require(QDir().rename(stage.filePath("pack"), target), ioError(target));
        return {};
    }
    catch (const std::exception& e) {
        return std::unexpected(QString::fromUtf8(e.what()));
    }
}

QVector<ReviewPack> ReviewPackStore::list(const QString& root)
{
    QVector<ReviewPack> result;
    try {
        const auto base = packRoot(root, false);
        const auto keys = QDir(base).entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks, QDir::Time);
        for (const auto& key : keys) {
            try {
                result.append(readPack(base, key));
            }
            catch (const std::exception&) {
                continue;
            }
        }
    }
    catch (const std::exception&) {
        return {};
    }
    return result;
}

std::expected<void, QString> ReviewPackStore::remove(const QString& root, const QString& key)
{
    try {
        const auto base = packRoot(root, false);
        readPack(base, key);
        QTemporaryDir stage(QDir(root).filePath(".staging-import-XXXXXX"));
        require(stage.isValid() && QDir().rename(QDir(base).filePath(key), stage.filePath("removed")), ioError(base));
        return {};
    }
    catch (const std::exception& e) {
        return std::unexpected(QString::fromUtf8(e.what()));
    }
}
} // namespace labelqt::services
