#pragma once
#include "ReviewSource.h"
#include "core/imagereview/ReviewState.h"
#include <QJsonObject>
#include <optional>

namespace labelqt::services {

// Records can only describe a pairing of two already authorized sources. No path is resolved from JSON.
class ReviewRecord {
    Q_DECLARE_TR_FUNCTIONS(ReviewRecord)
public:
    ReviewRecord(const ReviewSource& a, const ReviewSource& b);
    QString key() const;
    struct Snapshot {
        ReviewSource a, b;
        core::ReviewState state;
    };
    static std::expected<Snapshot, QString> inspect(const QString& path);
    std::optional<QByteArray> verifiedBytes(const QString& path) const;
    std::expected<QByteArray, QString> encode(const core::ReviewState& state) const;
    std::expected<core::ReviewState, QString> read(const QString& path);
    std::expected<void, QString> save(const QString& path, const core::ReviewState& state, bool createOnly = false);

private:
    std::expected<core::ReviewState, QString> decode(const QJsonObject& obj);
    bool canPass(const core::ReviewRow& row) const;
    QJsonObject m_manifest;
    bool m_portable{};
    QStringList m_a, m_b;
    QByteArray m_revision;
    QString m_path;
    QUuid m_task{QUuid::createUuid()};
    int m_number{};
};
} // namespace labelqt::services
