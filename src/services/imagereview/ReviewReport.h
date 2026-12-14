#pragma once
#include "ImageReviewReportService.h"
#include <QObject>

namespace labelqt::services {
class ImageReviewSession;

// Transient export choices. Neither the portable record nor the project owns these.
class ReviewReport final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString summary READ summary NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QStringList warnings READ warnings NOTIFY changed)
    Q_PROPERTY(QStringList subjects READ subjects NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(int attached READ attached NOTIFY changed)
public:
    explicit ReviewReport(ImageReviewSession& session);
    ~ReviewReport() override;
    Q_INVOKABLE bool preferAnnotated() const;
    Q_INVOKABLE void reset();
    Q_INVOKABLE void filter(int scope, const QString& range, int categories, int states, bool overview, bool original,
                            bool annotated);
    Q_INVOKABLE QStringList translations(int index) const;
    Q_INVOKABLE QString preview(int index) const;
    Q_INVOKABLE int selection(int index) const;
    Q_INVOKABLE void select(int index, int translation);
    Q_INVOKABLE void prepare();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void discard();
    QString summary() const
    {
        return m_content.summary;
    }
    QString error() const
    {
        return m_error;
    }
    QStringList warnings() const
    {
        return m_content.warnings;
    }
    QStringList subjects() const
    {
        return m_subjects;
    }
    int count() const
    {
        return m_content.count;
    }
    int attached() const
    {
        return int(m_selected.size());
    }
    bool busy() const
    {
        return bool(m_cancel);
    }
    std::optional<ReviewReportContent> take(bool placeholders);
    void save(const QString& path, ImageReviewReportService::Format format, bool placeholders,
              std::optional<QFileInfo> replacement);
signals:
    void changed();
    void ready();
    void saved();
    void invalidated();

private:
    bool hasLabels() const;
    struct Subject {
        int number;
        int original;
    };
    QStringList labelTexts(int index) const;
    void invalidate();
    ImageReviewSession& m_session;
    ReviewRecord::Snapshot m_data;
    int m_layer{-1}, m_current{-1};
    QVector<int> m_rows;
    QStringList m_subjects;
    QList<Subject> m_choices;
    struct Selection {
        int index{};
        QString text;
    };
    QHash<int, Selection> m_selected;
    ReviewReportContent m_content;
    std::optional<ReviewReportContent> m_prepared;
    QString m_error;
    ReviewSource::Cancel m_cancel;
};
} // namespace labelqt::services
