#pragma once

#include "ProjectTransferService.h"
#include "services/imagereview/ReviewSource.h"

namespace labelqt::services {

// Detached, disposable staging. Only the mobile store can publish a persistent pack.
struct ReviewArchive {
    Q_DECLARE_TR_FUNCTIONS(ReviewArchive)
public:
    enum class Use { TemporaryOriginal, TemporaryResult, StoredPack };
    ReviewInventory inventory;
    QString title;
    QString key;

    static std::expected<ReviewArchive, QString> unpack(const QTemporaryDir& stage, const QString& path,
                                                        const QString& displayName, const TransferLimits& limits,
                                                        Use use, const std::atomic_bool* cancel = nullptr);
    static ReviewSource::Result open(const QString& path, const ReviewSource::Cancel& cancel, bool withLabels);
};
} // namespace labelqt::services
