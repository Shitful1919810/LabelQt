#pragma once
#include "ReviewRevision.h"
#include <QObject>

namespace labelqt::services {
class ImageReviewSession;

// Previewing a record or revision is side-effect free. Both frontends must explicitly confirm.
class ReviewIntake final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool pending READ pending NOTIFY changed)
    Q_PROPERTY(bool importing READ importing NOTIFY changed)
    Q_PROPERTY(bool patch READ patch WRITE setPatch NOTIFY changed)
    Q_PROPERTY(QString title READ title NOTIFY changed)
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QVariantList changes READ changes NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
public:
    explicit ReviewIntake(ImageReviewSession& session) : m_session(session) {}
    bool pending() const
    {
        return m_candidate.has_value();
    }
    bool importing() const
    {
        return m_incoming.has_value();
    }
    QString title() const
    {
        return m_candidate ? m_candidate->title : QString{};
    }
    bool patch() const
    {
        return m_patch;
    }
    QString summary() const
    {
        return m_plan.summary;
    }
    QVariantList changes() const
    {
        return m_plan.changes;
    }
    QString error() const
    {
        return m_plan.error;
    }
    void setPatch(bool patch);
    bool stage(ReviewSource source);
    bool open(const QString& path);
    Q_INVOKABLE bool apply();
    Q_INVOKABLE void discard();
    Q_INVOKABLE QStringList copies() const;
    Q_INVOKABLE bool restore(const QString& name);
    Q_INVOKABLE bool removeCopy(const QString& name);
signals:
    void changed();
    void ready();

private:
    void plan();
    QString folder() const;
    ImageReviewSession& m_session;
    std::optional<ReviewRecord::Snapshot> m_incoming;
    std::optional<ReviewSource> m_candidate;
    ReviewRevision m_plan;
    QString m_targetPath;
    std::optional<ReviewRecord> m_target;
    bool m_patch{};
};
} // namespace labelqt::services
