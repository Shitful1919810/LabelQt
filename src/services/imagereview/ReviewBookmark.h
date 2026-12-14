#pragma once

#include "ReviewSource.h"
#include <QPointF>
#include <optional>

namespace labelqt::services {

// Private, replaceable reading position. Never exported as a portable pairing record.
struct ReviewBookmark {
    struct Side {
        ReviewOrigin origin;
        QString name;
        QByteArray digest;
        QPointF center{0.5, 0.5};
        double zoom{1};
        bool matches(const ReviewPage* page) const;
    };
    QString context;
    Side original, result;
    bool split{true};
    bool pinned{};
    bool linked{};
    // A single, differently named result is anchored at the page where the user picked it.
    QList<ReviewOrigin> patches;
    QString recordKey;
    QString singleSourceKey;
    int singleAnchor{-1};

    static std::optional<ReviewBookmark> read(const QString& folder);
    bool write(const QString& folder) const;
    static void forget(const QString& folder);
};

} // namespace labelqt::services
