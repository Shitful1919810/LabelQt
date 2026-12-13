#pragma once
#include "ReviewSource.h"
#include "core/imagereview/ReviewMapping.h"
#include <QJsonObject>

namespace labelqt::services {

// Records can only describe a pairing of two already authorized sources. No path is resolved from JSON.
class ReviewRecord {
    Q_DECLARE_TR_FUNCTIONS(ReviewRecord)
public:
    ReviewRecord(const ReviewSource& a, const ReviewSource& b);
    QString key() const;
    std::expected<core::ReviewMapping, QString> read(const QString& path);
    std::expected<void, QString> save(const QString& path, const core::ReviewMapping& rows, bool createOnly = false);

private:
    QJsonObject m_manifest;
    QStringList m_a, m_b;
    QByteArray m_revision;
    QString m_path;
    QUuid m_task{QUuid::createUuid()};
    int m_number{};
};
} // namespace labelqt::services
