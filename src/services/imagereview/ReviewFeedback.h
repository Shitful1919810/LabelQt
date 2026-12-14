#pragma once
#include "core/imagereview/ReviewState.h"
#include <QObject>
#include <QUrl>
#include <QVariantList>

namespace labelqt::services {
class ImageReviewSession;

// One transient selection for both frontends. Only commit() publishes a durable change.
class ReviewFeedback final : public QObject {
    Q_OBJECT
    Q_PROPERTY(int missingCategory READ missingCategory CONSTANT)
    Q_PROPERTY(QStringList categories READ categories CONSTANT)
    Q_PROPERTY(QVariantList issues READ issues NOTIFY changed)
    Q_PROPERTY(QVariantList markers READ markers NOTIFY changed)
    Q_PROPERTY(bool passed READ passed NOTIFY changed)
    Q_PROPERTY(bool canPass READ canPass NOTIFY changed)
    Q_PROPERTY(bool canMark READ canMark NOTIFY changed)
    Q_PROPERTY(bool marking READ marking NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QUrl preview READ preview NOTIFY previewChanged)
public:
    explicit ReviewFeedback(ImageReviewSession& session);
    static int missingCategory()
    {
        return core::ReviewIssue::Missing;
    }
    QStringList categories() const;
    QVariantList issues() const
    {
        return m_issues;
    }
    QVariantList markers() const;
    // Returns the saved issue number, or zero on failure.
    Q_INVOKABLE int recordPreview();
    Q_INVOKABLE void discardPreview();
    bool passed() const;
    bool canPass() const;
    bool canMark() const;
    bool editing() const
    {
        return m_marking || !m_draft.id.isNull() || m_busy;
    }
    bool marking() const
    {
        return m_marking;
    }
    bool busy() const
    {
        return m_busy;
    }
    QUrl preview() const;
    const QByteArray& png() const
    {
        return m_png;
    }
    Q_INVOKABLE void togglePass();
    Q_INVOKABLE void mark();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE bool redraw(int category, QString note, bool resolved);
    Q_INVOKABLE void select(QRectF region);
    Q_INVOKABLE void open(int number);
    Q_INVOKABLE bool save(int category, QString note, bool resolved);
    Q_INVOKABLE bool render(int category, QString note, bool resolved, bool withOriginal);
    Q_INVOKABLE bool remove();
signals:
    void changed();
    void redrawing();
    void editRequested(int number, int category, QString note, bool resolved);
    void dismissed();
    void previewChanged();

private:
    void rebuild();
    bool updateDraft(int category, QString note, bool resolved);
    bool record();
    void locate();
    bool m_locating{};
    ImageReviewSession& m_session;
    QVariantList m_issues;
    core::ReviewIssue m_draft;
    QByteArray m_png;
    bool m_marking{}, m_busy{};
    quint64 m_generation{};
};
} // namespace labelqt::services
