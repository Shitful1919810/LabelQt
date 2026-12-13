#include "ReviewRecord.h"
#include "core/AtomicFileWriter.h"
#include <QCryptographicHash>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QSet>

namespace labelqt::services {
namespace {
constexpr qint64 maxBytes = 24 * 1024 * 1024;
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

QByteArray readBytes(const QString& path)
{
    QFile file(path);
    if (!QFileInfo(path).isFile() || QFileInfo(path).isSymLink() || !file.open(QIODevice::ReadOnly))
        return {};
    const auto bytes = file.read(maxBytes + 1);
    return file.error() == QFileDevice::NoError && bytes.size() <= maxBytes ? bytes : QByteArray{};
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

const QStringList bases{"path", "stem", "manual", "unmatched"};
} // namespace

ReviewRecord::ReviewRecord(const ReviewSource& a, const ReviewSource& b)
{
    m_manifest = {{"original", manifest(a, m_a, "a")}, {"result", manifest(b, m_b, "b")}};
}

QString ReviewRecord::key() const
{
    return QString::fromLatin1(digest(QJsonDocument(m_manifest).toJson(QJsonDocument::Compact)).toHex());
}

std::expected<core::ReviewMapping, QString> ReviewRecord::read(const QString& path)
{
    const auto invalid =
        std::unexpected(tr("Invalid review record or different image sources. The current pairing was kept."));
    const auto bytes = readBytes(path);
    const auto obj = QJsonDocument::fromJson(bytes).object();
    const auto task = QUuid(obj.value("task").toString());
    const int number = obj.value("revision").toInt(-1);
    if (obj.size() != 6 || obj.value("format") != "labelqt-qc" || obj.value("version").toInt() != 1 || task.isNull() ||
        number < 1 || number >= 1000000000 || obj.value("sources") != m_manifest || !obj.value("pairs").isArray())
        return invalid;
    const auto a = indexes(m_a), b = indexes(m_b);
    const auto pairs = obj.value("pairs").toArray();
    if (pairs.size() > m_a.size() + m_b.size())
        return invalid;
    core::ReviewMapping rows;
    QSet<QUuid> seen;
    for (const auto& value : pairs) {
        const auto row = value.toObject();
        const auto basis = bases.indexOf(row.value("basis").toString());
        const auto uid = QUuid(row.value("id").toString());
        if (row.size() != 4 || basis < 0 || !row.value("a").isString() || !row.value("b").isString() || uid.isNull() ||
            seen.contains(uid) || uid != pairId(task, row.value("a").toString(), row.value("b").toString()))
            return invalid;
        seen.insert(uid);
        rows.append({a.value(row.value("a").toString(), -2), b.value(row.value("b").toString(), -2),
                     static_cast<core::MatchBasis>(basis)});
    }
    if (!core::validReviewMapping(rows, static_cast<int>(m_a.size()), static_cast<int>(m_b.size())))
        return invalid;
    m_path = path;
    m_revision = digest(bytes);
    m_task = task;
    m_number = number;
    return rows;
}

std::expected<void, QString> ReviewRecord::save(const QString& path, const core::ReviewMapping& rows, bool createOnly)
{
    const auto error = std::unexpected(tr("Cannot save the review record. Check space or reload the latest record."));
    if (!core::validReviewMapping(rows, static_cast<int>(m_a.size()), static_cast<int>(m_b.size())) ||
        !path.endsWith(".labelqt-qc.json", Qt::CaseInsensitive) || m_number >= 999999999)
        return error;
    QJsonArray pairs;
    for (const auto& row : rows) {
        const auto a = m_a.value(row.a), b = m_b.value(row.b);
        const auto uid = id(pairId(m_task, a, b));
        pairs.append(QJsonObject{{"id", uid}, {"a", a}, {"b", b}, {"basis", bases.at(static_cast<int>(row.basis))}});
    }
    const auto bytes = QJsonDocument(QJsonObject{{"format", "labelqt-qc"},
                                                 {"version", 1},
                                                 {"task", id(m_task)},
                                                 {"revision", m_number + 1},
                                                 {"sources", m_manifest},
                                                 {"pairs", pairs}})
                           .toJson(QJsonDocument::Compact);
    QLockFile lock(path + ".lock");
    if (bytes.size() > maxBytes || !lock.tryLock(0) || QFileInfo(path).isSymLink())
        return error;
    const bool replacing = !createOnly && path == m_path && !m_revision.isEmpty();
    if (replacing && digest(readBytes(path)) != m_revision)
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
