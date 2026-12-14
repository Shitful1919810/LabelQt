#include "ReviewBookmark.h"
#include "core/AtomicFileWriter.h"
#include "services/io/BoundedJsonIo.h"
#include <QDir>

namespace labelqt::services {
namespace {
constexpr BoundedJsonIo::Limits limits{8 * 1024 * 1024, 4 * ReviewSource::limit + 512, 6};
QString location(const QString& folder)
{
    return QDir(folder).filePath("last-view.json");
}

QJsonObject encode(const ReviewBookmark::Side& side)
{
    return {{"kind", int(side.origin.kind)},
            {"items", QJsonArray::fromStringList(side.origin.items)},
            {"name", side.name},
            {"digest", QString::fromLatin1(side.digest.toHex())},
            {"x", side.center.x()},
            {"y", side.center.y()},
            {"zoom", side.zoom}};
}

bool decode(const QJsonObject& data, ReviewBookmark::Side& side)
{
    if (!BoundedJsonIo::isInteger(data["kind"], ReviewOrigin::None, ReviewOrigin::Pack))
        return false;
    side.origin.kind = static_cast<ReviewOrigin::Kind>(data["kind"].toInt());
    const auto items = data["items"].toArray();
    const auto kind = side.origin.kind;
    if (items.size() > ReviewSource::limit || (kind == ReviewOrigin::None) != items.isEmpty() ||
        (kind != ReviewOrigin::Files && items.size() > 1))
        return false;
    for (const auto& value : items) {
        const auto text = value.toString();
        if (text.isEmpty() || text.contains(QChar::Null))
            return false;
        side.origin.items.append(text);
    }
    side.name = data["name"].toString();
    side.digest = QByteArray::fromHex(data["digest"].toString().toLatin1());
    side.center = {data["x"].toDouble(-1), data["y"].toDouble(-1)};
    side.zoom = data["zoom"].toDouble(-1);
    return side.center.x() >= 0 && side.center.x() <= 1 && side.center.y() >= 0 && side.center.y() <= 1 &&
           side.zoom > 0;
}
} // namespace

bool ReviewBookmark::Side::matches(const ReviewPage* page) const
{
    return page && !digest.isEmpty() && page->name == name && page->digest == digest;
}

std::optional<ReviewBookmark> ReviewBookmark::read(const QString& folder)
{
    if (folder.isEmpty())
        return {};
    const auto data = BoundedJsonIo::read(location(folder), limits, {});
    ReviewBookmark bookmark;
    if (!data || data->value("version").toInt() != 1 ||
        !decode(data->value("original").toObject(), bookmark.original) ||
        !decode(data->value("result").toObject(), bookmark.result))
        return {};
    const auto patches = data->value("patches").toArray();
    if (patches.size() > ReviewSource::maxPatches)
        return {};
    for (const auto& patch : patches) {
        ReviewBookmark::Side part;
        if (!decode(patch.toObject(), part) || part.origin.kind == ReviewOrigin::None)
            return {};
        bookmark.patches.append(part.origin);
    }
    bookmark.recordKey = data->value("record").toString();
    if (!BoundedJsonIo::isDigest(bookmark.recordKey))
        bookmark.recordKey.clear();
    bookmark.context = data->value("context").toString();
    bookmark.split = data->value("split").toBool(true);
    bookmark.pinned = data->value("pinned").toBool();
    bookmark.linked = data->value("linked").toBool();
    bookmark.singleSourceKey = data->value("singleSourceKey").toString();
    bookmark.singleAnchor = data->value("singleAnchor").toInt(-1);
    return bookmark;
}

bool ReviewBookmark::write(const QString& folder) const
{
    if (folder.isEmpty() || !QDir().mkpath(folder) || !BoundedJsonIo::writableFile(location(folder)))
        return false;
    QJsonArray layers;
    for (const auto& origin : patches) {
        Side layer;
        layer.origin = origin;
        layers.append(encode(layer));
    }
    const auto bytes = BoundedJsonIo::encode({{"version", 1},
                                              {"context", context},
                                              {"patches", layers},
                                              {"record", recordKey},
                                              {"original", encode(original)},
                                              {"result", encode(result)},
                                              {"split", split},
                                              {"pinned", pinned},
                                              {"linked", linked},
                                              {"singleSourceKey", singleSourceKey},
                                              {"singleAnchor", singleAnchor}},
                                             limits, {});
    return bytes && core::AtomicFileWriter::write(location(folder), *bytes);
}

void ReviewBookmark::forget(const QString& folder)
{
    if (!folder.isEmpty())
        QFile::remove(location(folder));
}
} // namespace labelqt::services
