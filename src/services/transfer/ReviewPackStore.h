#pragma once
#include "ProjectTransferService.h"

namespace labelqt::services {

struct ReviewPack {
    QString key, title, directory;
};

// Read-only image sources are not translation projects. Serialize publications with workspace transfers.
class ReviewPackStore final {
public:
    static std::expected<void, QString> importPack(const QString& root, const QString& path, const QString& displayName,
                                                   const TransferLimits& limits = {});
    static QVector<ReviewPack> list(const QString& root);
    static std::expected<void, QString> remove(const QString& root, const QString& key);
};
} // namespace labelqt::services
