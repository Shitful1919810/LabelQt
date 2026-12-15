#include "ReviewRecord.h"
#include "core/AtomicFileWriter.h"
#include "services/io/BoundedJsonIo.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QSet>
#include <algorithm>
#include <array>

namespace labelqt::services {
namespace {
constexpr qint64 maxBytes = 24 * 1024 * 1024;
constexpr BoundedJsonIo::Limits limits{maxBytes, 600000, 10};
QByteArray digest(const QByteArray& bytes)
{
    return QCryptographicHash::hash(bytes, QCryptographicHash::Sha256);
}
QString id(const QUuid& value)
{
    return value.toString(QUuid::WithoutBraces);
}

QJsonArray manifest(const ReviewSource& source, QStringList& ids, const QByteArray& role)
{
    QJsonArray entries;
    for (const auto& page : source.pages) {
        const auto key = role + QByteArray::number(ids.size()) + ":" + page.name.toUtf8();
        const auto uid = id(QUuid::createUuidV5(QUuid("{48fd186e-ed7a-4cc7-8449-3a4bb731166e}"), key));
        ids.append(uid);
        entries.append(QJsonObject{{"id", uid},
                                   {"name", page.name},
                                   {"sha256", QString::fromLatin1(page.digest.toHex())},
                                   {"width", page.size.width()},
                                   {"height", page.size.height()}});
    }
    return entries;
}

QHash<QString, int> indexes(const QStringList& ids)
{
    QHash<QString, int> result;
    result.insert({}, -1);
    for (int i = 0; i < ids.size(); ++i)
        result.insert(ids.at(i), i);
    return result;
}
QUuid pairId(const QUuid& task, const QString& a, const QString& b)
{
    return QUuid::createUuidV5(task, (a + ":" + b).toLatin1());
}

// Append only: v2 stores category codes, independent of the order in the editor.
using Issue = core::ReviewIssue;
constexpr std::array categoryCodes{Issue::Omission, Issue::Typo,    Issue::Layout, Issue::Retouch,
                                   Issue::Other,    Issue::Missing, Issue::Font};
static_assert(categoryCodes.size() == Issue::Missing + 1);

int categoryCode(int category)
{
    return static_cast<int>(std::ranges::find(categoryCodes, category) - categoryCodes.begin());
}

const QStringList bases{"path", "stem", "manual", "unmatched", "adjusted", "number", "order"};
} // namespace

ReviewRecord::ReviewRecord(const ReviewSource& a, const ReviewSource& b)
{
    m_manifest = {{"original", manifest(a, m_a, "a")}, {"result", manifest(b, m_b, "b")}};
    const auto portable = [](const ReviewSource& source) {
        return !source.pages.isEmpty() && source.pages.size() <= ReviewSource::limit &&
               std::ranges::all_of(source.pages, [](const ReviewPage& page) {
                   return ReviewPage::portableName(page.name) &&
                          (page.digest.isEmpty() ? page.size == QSize{}
                                                 : page.digest.size() == 32 && !page.size.isEmpty());
               });
    };
    m_portable = portable(a) && portable(b);
}

bool ReviewRecord::canPass(const core::ReviewRow& row) const
{
    return row.a >= 0 && row.b >= 0 &&
           !m_manifest["original"].toArray().at(row.a).toObject()["sha256"].toString().isEmpty() &&
           !m_manifest["result"].toArray().at(row.b).toObject()["sha256"].toString().isEmpty();
}

QString ReviewRecord::key() const
{
    return QString::fromLatin1(digest(QJsonDocument(m_manifest).toJson(QJsonDocument::Compact)).toHex());
}

std::expected<core::ReviewState, QString> ReviewRecord::read(const QString& path)
{
    const auto invalid =
        std::unexpected(tr("Invalid review record or different image sources. The current pairing was kept."));
    const auto bytes = BoundedJsonIo::readBytes(path, limits.bytes, invalid.error());
    if (!bytes)
        return invalid;
    const auto obj = BoundedJsonIo::parse(*bytes, limits, invalid.error());
    if (!obj)
        return invalid;
    auto state = decode(*obj);
    if (state) {
        m_path = path;
        m_revision = digest(*bytes);
    }
    return state;
}

std::expected<ReviewRecord::Snapshot, QString> ReviewRecord::inspect(const QString& path)
{
    const auto invalid =
        std::unexpected(tr("Invalid review record or different image sources. The current pairing was kept."));
    const auto obj = BoundedJsonIo::read(path, limits, invalid.error());
    if (!obj)
        return invalid;
    Snapshot snapshot;
    const auto sources = obj->value("sources").toObject();
    for (auto* side : {&snapshot.a, &snapshot.b}) {
        const auto entries = sources.value(side == &snapshot.a ? "original" : "result").toArray();
        if (entries.isEmpty() || entries.size() > ReviewSource::limit)
            return invalid;
        for (const auto& entry : entries) {
            const auto o = entry.toObject();
            const auto name = o["name"].toString();
            const auto hash = o["sha256"];
            const QSize size(o["width"].toInt(), o["height"].toInt());
            if (!BoundedJsonIo::isDigest(hash) && hash != QStringLiteral(""))
                return invalid;
            side->pages.append({name, {}, QByteArray::fromHex(hash.toString().toLatin1()), size, {}});
        }
    }
    // Regenerate every ID from the inert inventory before accepting any cross-reference.
    auto state = ReviewRecord(snapshot.a, snapshot.b).decode(*obj);
    if (!state)
        return invalid;
    snapshot.state = std::move(*state);
    return snapshot;
}

std::expected<core::ReviewState, QString> ReviewRecord::decode(const QJsonObject& obj)
{
    const auto invalid =
        std::unexpected(tr("Invalid review record or different image sources. The current pairing was kept."));
    const auto task = QUuid(obj.value("task").toString());
    const int number = obj.value("revision").toInt(-1);
    const int version = obj.value("version").toInt();
    if (!m_portable || !((version == 1 && obj.size() == 6) || (version >= 2 && version <= 4 && obj.size() == 8)) ||
        obj.value("format") != "labelqt-qc" || task.isNull() || number < 1 || number >= 1000000000 ||
        obj.value("sources") != m_manifest || !obj.value("pairs").isArray())
        return invalid;
    const auto a = indexes(m_a), b = indexes(m_b);
    const auto pairs = obj.value("pairs").toArray();
    if (pairs.size() > m_a.size() + m_b.size())
        return invalid;
    core::ReviewState state;
    QSet<QUuid> seen;
    for (const auto& value : pairs) {
        const auto row = value.toObject();
        const auto basis = bases.indexOf(row.value("basis").toString());
        const auto uid = QUuid(row.value("id").toString());
        if (row.size() != (version == 1   ? 4
                           : version == 2 ? 5
                                          : 6) ||
            basis < 0 || (version < 4 && basis >= static_cast<int>(core::MatchBasis::Adjusted)) ||
            !row.value("a").isString() || !row.value("b").isString() || uid.isNull() || seen.contains(uid) ||
            uid != pairId(task, row.value("a").toString(), row.value("b").toString()))
            return invalid;
        seen.insert(uid);
        state.rows.append({a.value(row.value("a").toString(), -2), b.value(row.value("b").toString(), -2),
                           static_cast<core::MatchBasis>(basis)});
        if (version >= 3) {
            if (!row["recheck"].isBool())
                return invalid;
            if (row["recheck"].toBool())
                state.recheck.insert(core::ReviewState::key(state.rows.last()));
        }
        if (version >= 2) {
            if (!row["passed"].isBool())
                return invalid;
            if (row["passed"].toBool()) {
                const auto& pair = state.rows.last();
                if (!canPass(pair))
                    return invalid;
                state.passed.insert(pair.a, pair.b);
            }
        }
    }
    if (version >= 2) {
        state.nextNumber = obj["next"].toInt(-1);
        if (!obj["issues"].isArray() || obj["issues"].toArray().size() > 10000)
            return invalid;
        for (const auto& entry : obj["issues"].toArray()) {
            const auto o = entry.toObject();
            const auto rect = o["region"].toArray();
            if (o.size() != (version >= 3 ? 8 : 7) || !o["image"].isString() || !o["note"].isString() ||
                !o["resolved"].isBool() || rect.size() != 4)
                return invalid;
            core::ReviewIssue issue;
            issue.id = QUuid(o["id"].toString());
            issue.number = o["number"].toInt(-1);
            const int code = o["category"].toInt(-1);
            if (code < 0 || code >= static_cast<int>(categoryCodes.size()))
                return invalid;
            issue.category = categoryCodes[static_cast<std::size_t>(code)];
            issue.image = (issue.missing() ? a : b).value(o["image"].toString(), -2);
            if (version >= 3 && !o["previous"].isNull()) {
                const auto p = o["previous"].toObject();
                const auto r = p["region"].toArray();
                if (p.size() != 3 || !ReviewPage::portableName(p["name"].toString()) ||
                    !BoundedJsonIo::isDigest(p["sha256"]) || r.size() != 4)
                    return invalid;
                issue.previous =
                    Issue::Evidence{p["name"].toString(), QByteArray::fromHex(p["sha256"].toString().toLatin1()),
                                    QRectF(r[0].toDouble(-1), r[1].toDouble(-1), r[2].toDouble(-1), r[3].toDouble(-1))};
            }
            issue.note = o["note"].toString();
            issue.resolved = o["resolved"].toBool();
            issue.region =
                QRectF(rect[0].toDouble(-1), rect[1].toDouble(-1), rect[2].toDouble(-1), rect[3].toDouble(-1));
            state.issues.append(issue);
        }
    }
    if (!state.valid(static_cast<int>(m_a.size()), static_cast<int>(m_b.size())))
        return invalid;
    m_task = task;
    m_number = number;
    return state;
}

std::expected<QByteArray, QString> ReviewRecord::encode(const core::ReviewState& state) const
{
    const auto error = std::unexpected(tr("Cannot save the review record. Check space or reload the latest record."));
    if (!m_portable || !state.valid(static_cast<int>(m_a.size()), static_cast<int>(m_b.size())) ||
        m_number >= 999999999)
        return error;
    const bool needsV4 =
        std::ranges::any_of(state.rows, [](const auto& row) { return row.basis >= core::MatchBasis::Adjusted; });
    const bool extended =
        needsV4 || !state.recheck.isEmpty() ||
        std::ranges::any_of(state.issues, [](const auto& issue) { return issue.previous.has_value(); });
    QJsonArray pairs;
    for (const auto& row : state.rows) {
        const auto a = m_a.value(row.a), b = m_b.value(row.b);
        const auto uid = id(pairId(m_task, a, b));
        QJsonObject pair{{"id", uid},
                         {"a", a},
                         {"b", b},
                         {"passed", state.passed.contains(row.a)},
                         {"basis", bases.at(static_cast<int>(row.basis))}};
        if (state.passed.contains(row.a) && !canPass(row))
            return error;
        if (extended)
            pair.insert("recheck", state.recheck.contains(core::ReviewState::key(row)));
        pairs.append(pair);
    }
    QJsonArray issues;
    for (const auto& issue : state.issues) {
        const auto& r = issue.region;
        QJsonObject item{{"id", id(issue.id)},
                         {"number", issue.number},
                         {"category", categoryCode(issue.category)},
                         {"image", (issue.missing() ? m_a : m_b).value(issue.image)},
                         {"resolved", issue.resolved},
                         {"note", issue.note},
                         {"region", QJsonArray{r.x(), r.y(), r.width(), r.height()}}};
        if (extended) {
            item["previous"] = QJsonValue::Null;
            if (issue.previous) {
                const auto& p = *issue.previous;
                if (!ReviewPage::portableName(p.name))
                    return error;
                const auto& rect = p.region;
                item["previous"] = QJsonObject{{"name", p.name},
                                               {"sha256", QString::fromLatin1(p.digest.toHex())},
                                               {"region", QJsonArray{rect.x(), rect.y(), rect.width(), rect.height()}}};
            }
        }
        issues.append(item);
    }
    const auto bytes = QJsonDocument(QJsonObject{{"format", "labelqt-qc"},
                                                 {"version", needsV4    ? 4
                                                             : extended ? 3
                                                                        : 2},
                                                 {"next", state.nextNumber},
                                                 {"issues", issues},
                                                 {"task", id(m_task)},
                                                 {"revision", m_number + 1},
                                                 {"sources", m_manifest},
                                                 {"pairs", pairs}})
                           .toJson(QJsonDocument::Compact);
    if (bytes.size() > maxBytes)
        return error;
    return bytes;
}

std::optional<QByteArray> ReviewRecord::verifiedBytes(const QString& path) const
{
    if (path != m_path || m_revision.isEmpty()) {
        if (QFileInfo::exists(path) || QFileInfo(path).isSymLink())
            return std::nullopt;
        return QByteArray{};
    }
    const auto bytes = BoundedJsonIo::readBytes(path, limits.bytes, {});
    if (!bytes || digest(*bytes) != m_revision)
        return std::nullopt;
    return *bytes;
}

std::expected<void, QString> ReviewRecord::save(const QString& path, const core::ReviewState& state, bool createOnly)
{
    const auto error = std::unexpected(tr("Cannot save the review record. Check space or reload the latest record."));
    const auto encoded = encode(state);
    if (!encoded || !path.endsWith(".labelqt-qc.json", Qt::CaseInsensitive))
        return error;
    const auto& bytes = *encoded;
    QLockFile lock(path + ".lock");
    if (!lock.tryLock(0) || QFileInfo(path).isSymLink())
        return error;
    const bool replacing = !createOnly && path == m_path && !m_revision.isEmpty();
    if (replacing && !verifiedBytes(path))
        return error;
    const auto result =
        replacing ? core::AtomicFileWriter::write(path, bytes) : core::AtomicFileWriter::writeNew(path, bytes);
    if (!result)
        return result;
    m_path = path;
    m_revision = digest(bytes);
    ++m_number;
    return {};
}
} // namespace labelqt::services
