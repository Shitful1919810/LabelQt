#pragma once
#include "ImageReviewPair.h"
#include "ReviewBookmark.h"
#include "ReviewFeedback.h"
#include "ReviewPageList.h"
#include "ReviewRecord.h"
#include "core/UndoStack.h"
#include <QUrl>
#include <functional>
#include <optional>

namespace labelqt::services {

class ImageReviewSession final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* pages READ pages CONSTANT)
    Q_PROPERTY(ReviewFeedback* feedback READ feedback CONSTANT)
    Q_PROPERTY(int pageCount READ pageCount NOTIFY mappingChanged)
    Q_PROPERTY(QStringList candidates READ candidates NOTIFY currentChanged)
    Q_PROPERTY(int index READ index NOTIFY currentChanged)
    Q_PROPERTY(int candidate READ candidate NOTIFY currentChanged)
    Q_PROPERTY(QString summary READ summary NOTIFY mappingChanged)
    Q_PROPERTY(bool hasOriginal READ hasOriginal NOTIFY currentChanged)
    Q_PROPERTY(bool hasResult READ hasResult NOTIFY currentChanged)
    Q_PROPERTY(bool sideBySide READ sideBySide WRITE setSideBySide NOTIFY sideBySideChanged)
    Q_PROPERTY(bool hasBoth READ hasBoth NOTIFY mappingChanged)
    Q_PROPERTY(bool choosingOriginal READ choosingOriginal NOTIFY currentChanged)
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY mappingChanged)
    Q_PROPERTY(bool canRedo READ canRedo NOTIFY mappingChanged)
    Q_PROPERTY(bool loading READ loading NOTIFY stateChanged)
    Q_PROPERTY(QString error READ error NOTIFY stateChanged)
    Q_PROPERTY(QString originalTitle READ originalTitle NOTIFY mappingChanged)
    Q_PROPERTY(QString resultTitle READ resultTitle NOTIFY mappingChanged)
    Q_PROPERTY(QStringList labelSources READ labelSources NOTIFY labelSourceChanged)
    Q_PROPERTY(int labelSource READ labelSource NOTIFY labelSourceChanged)
    Q_PROPERTY(QString originalName READ originalName NOTIFY currentChanged)
    Q_PROPERTY(QString resultName READ resultName NOTIFY currentChanged)
    Q_PROPERTY(QUrl originalSource READ originalSource NOTIFY currentChanged)
    Q_PROPERTY(QUrl resultSource READ resultSource NOTIFY currentChanged)
public:
    explicit ImageReviewSession(QString storage);
    ~ImageReviewSession() override;
    using Loader = std::function<ReviewSource::Result(const ReviewSource::Cancel&)>;
    using Resolver = std::function<Loader(const ReviewOrigin&, bool original)>;
    bool resume(const QString& context, const Resolver& resolve);
    ReviewFeedback* feedback()
    {
        return &m_feedback;
    }
    void checkpoint();
    Q_INVOKABLE void resetSources();
    bool sideBySide() const
    {
        return m_split;
    }
    void setSideBySide(bool split);
    void load(bool original, Loader loader, ReviewOrigin origin = {});
    void setSource(bool original, ReviewSource source);
    void clear();
    ImageReviewPair* pair()
    {
        return &m_pair;
    }
    QAbstractItemModel* pages()
    {
        return &m_pages;
    }
    int pageCount() const
    {
        return m_pages.rowCount();
    }
    int index() const
    {
        return m_index;
    }
    QStringList candidates() const;
    int candidate() const;
    bool hasOriginal() const
    {
        return current().a >= 0;
    }
    bool hasResult() const
    {
        return current().b >= 0;
    }
    bool hasBoth() const
    {
        return !m_a.pages.isEmpty() && !m_b.pages.isEmpty();
    }
    bool choosingOriginal() const
    {
        return !hasOriginal();
    }
    bool canUndo() const
    {
        return m_history.canUndo();
    }
    bool canRedo() const
    {
        return m_history.canRedo();
    }
    bool loading() const
    {
        return m_loadingA || m_loadingB;
    }
    QString error() const
    {
        return m_error;
    }
    QString summary() const
    {
        return m_summary;
    }
    bool usesPack(const QString& key) const
    {
        const auto uses = [&](const ReviewSource& s) {
            return s.origin.kind == ReviewOrigin::Pack && s.origin.key() == key;
        };
        return uses(m_a) || uses(m_b);
    }
    QString originalTitle() const
    {
        return m_a.title;
    }
    QString resultTitle() const
    {
        return m_b.title;
    }
    QStringList labelSources() const;
    int labelSource() const
    {
        return m_labelSource;
    }
    Q_INVOKABLE void selectLabelSource(int index);
    QString originalName() const;
    QString resultName() const;
    QUrl originalSource() const;
    QUrl resultSource() const;
    const ReviewPage* page(bool original) const;
    Q_INVOKABLE void navigate(int row);
    Q_INVOKABLE bool assign(int candidate, int count);
    Q_INVOKABLE int maximumCount(int candidate) const;
    Q_INVOKABLE QUrl previewSource(bool original, int candidate) const;
    const ReviewPage* previewPage(bool original, int candidate) const;
    Q_INVOKABLE QString preview(int candidate, int count) const;
    Q_INVOKABLE void undo();
    Q_INVOKABLE void redo();
    Q_INVOKABLE void cancel();
    void showError(QString error);
    bool hasVerdicts() const
    {
        return !m_state.passed.isEmpty() || !m_state.issues.isEmpty();
    }
    bool importRecord(const QString& path);
    bool exportRecord(const QString& path);
signals:
    void sideBySideChanged();
    void labelSourceChanged();
    void currentChanged();
    void mappingChanged();
    void stateChanged();

private:
    core::ReviewRow current() const
    {
        return m_state.rows.value(m_index);
    }
    void startLoad(bool original, Loader loader, ReviewOrigin origin);
    void finishLoad(bool original, ReviewSource::Result source);
    void restoreView();
    void rebuild(int index, const ReviewBookmark* bookmark = nullptr);
    void updateLabels(bool resetFilter = false);
    void stepHistory(bool forward);
    friend class ReviewFeedback;
    void publish(int index, bool reload);
    bool commit(core::ReviewState next, int index);
    QString describe(const core::ReviewRow& row) const;
    struct Restore {
        ReviewBookmark bookmark;
        ReviewSource a, b;
        QString error;
    };
    QString m_context;
    bool m_split{true};
    std::optional<Restore> m_restoring;
    std::optional<ReviewBookmark> m_pendingView;
    ReviewSource m_a, m_b;
    ReviewSource::Cancel m_loadingA, m_loadingB;
    ImageReviewPair m_pair;
    core::ReviewState m_state;
    ReviewFeedback m_feedback{*this};
    ReviewPageList m_pages;
    QString m_error, m_summary, m_storage, m_draft;
    std::optional<ReviewRecord> m_record;
    core::UndoStack m_history;
    int m_index{-1};
    int m_labelSource{-1};
};
} // namespace labelqt::services
