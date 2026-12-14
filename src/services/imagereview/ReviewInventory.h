#pragma once

#include "core/Label.h"
#include <QHash>
#include <QStringList>
#include <QVector>
#include <atomic>

namespace labelqt::services {
struct TransferLimits;

// Keys index the naturally sorted image inventory, never the order in a TXT.
struct ReviewLabelLayer {
    QString name;
    QStringList groups;
    QHash<int, QVector<core::Label>> pages;
};

struct ReviewInventory {
    QStringList images;
    QVector<ReviewLabelLayer> layers;

    // Internal source discovery; violations of the resource budget propagate to the import boundary.
    static ReviewInventory discover(const QString& root, const QStringList& files, const TransferLimits& limits,
                                    const std::atomic_bool* cancel, bool withLabels = true);
};
} // namespace labelqt::services
