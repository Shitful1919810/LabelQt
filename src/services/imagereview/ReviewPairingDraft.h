#pragma once
#include "ReviewSource.h"
#include "core/UndoStack.h"
#include "core/imagereview/ReviewMapping.h"
#include <QSet>
#include <QUrl>
#include <QVariantMap>

namespace labelqt::services {
class ImageReviewSession;

// The UI addresses rows in the canonical mapping, never positions in a filtered view.
class ReviewPairingDraft final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int revision READ revision NOTIFY changed)
    Q_PROPERTY(bool dirty READ dirty NOTIFY changed)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY changed)
    Q_PROPERTY(int missingA READ missingA NOTIFY changed)
    Q_PROPERTY(int missingB READ missingB NOTIFY changed)
    Q_PROPERTY(int paired READ paired NOTIFY changed)
    Q_PROPERTY(int approvalsLost READ approvalsLost NOTIFY changed)
    Q_PROPERTY(QString notice READ notice NOTIFY changed)
public:
    explicit ReviewPairingDraft(ImageReviewSession& session);
    static QString inferenceLabel(core::MatchBasis basis);
    Q_INVOKABLE void begin();
    Q_INVOKABLE void discard();
    Q_INVOKABLE bool apply(int focus);
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void matchNames();
    Q_INVOKABLE void pin(const QList<int>& rows, bool fixed);
    Q_INVOKABLE void detach(const QList<int>& rows);
    Q_INVOKABLE bool pair(int a, int b, int count, bool exchange);
    Q_INVOKABLE QList<int> filtered(int filter, const QString& query) const;
    Q_INVOKABLE QList<int> candidates(bool original, int around, int filter, const QString& query) const;
    Q_INVOKABLE QVariantMap info(int index) const;
    Q_INVOKABLE QVariantMap range(int a, int b) const;
    Q_INVOKABLE QString name(bool original, int page) const;
    Q_INVOKABLE QUrl source(bool original, int page) const;
    Q_INVOKABLE int owner(int b) const
    {
        return m_owner.value(b, -1);
    }
    const ReviewPage* page(bool original, int index) const;
    const core::ReviewMapping& rows() const
    {
        return m_rows;
    }
    bool modified(int index) const;
    int revision() const
    {
        return m_revision;
    }
    bool dirty() const
    {
        return m_rows != m_base;
    }
    bool canUndo() const
    {
        return m_history.canUndo();
    }
    bool canRedo() const
    {
        return m_history.canRedo();
    }
    int missingA() const
    {
        return static_cast<int>(m_rows.size()) - m_originals;
    }
    int missingB() const
    {
        return static_cast<int>(m_rows.size() - m_owner.size());
    }
    int paired() const
    {
        return m_originals - missingB();
    }
    int approvalsLost() const
    {
        return m_lost;
    }
    QString notice() const
    {
        return m_notice;
    }
signals:
    void changed();
    void invalidated();

private:
    bool stage(core::ReviewMapping next);
    void refresh(QString notice = {});
    ImageReviewSession& m_session;
    core::ReviewMapping m_base, m_rows, m_matches;
    QVector<int> m_owner;
    QSet<int> m_spares;
    int m_originals{}, m_lost{}, m_revision{};
    QString m_notice;
    core::UndoStack m_history;
    bool m_applying{};
};
} // namespace labelqt::services
