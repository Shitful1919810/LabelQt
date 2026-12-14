#pragma once
#include "ReviewRecord.h"
#include <QVariantList>

namespace labelqt::services {
// A candidate owns the incoming archive lifetime until it is published or discarded.
struct ReviewRevision {
    Q_DECLARE_TR_FUNCTIONS(ReviewRevision)
public:
    ReviewSource result;
    core::ReviewState state;
    QVariantList changes;
    QString summary;
    QString error;
    int first{-1};
    static ReviewRevision plan(const ReviewRecord::Snapshot& old, const ReviewSource& original, ReviewSource incoming,
                               bool patch, bool importing);
    static ReviewSource::Result overlay(const ReviewSource& base, const ReviewSource& patch);
};
} // namespace labelqt::services
