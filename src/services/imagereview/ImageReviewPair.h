#pragma once

#include "core/Label.h"
#include <QObject>
#include <QSizeF>
#include <QStringList>

namespace labelqt::services {

// Zoom is relative to the pane width, not to the pixel dimensions of a decoded preview.
class ReviewViewport final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QPointF center READ center NOTIFY changed)
    Q_PROPERTY(double zoom READ zoom NOTIFY changed)
public:
    QPointF center() const
    {
        return m_center;
    }
    double zoom() const
    {
        return m_zoom;
    }
    Q_INVOKABLE void moveTo(QPointF center, double zoom);
    // The anchor is an image fraction; the pointer offset is from the pane centre in logical pixels.
    Q_INVOKABLE void zoomAt(QPointF anchor, QPointF offset, double zoom, QSizeF displayedSize);
    void fitWidth(QSizeF image, QSizeF pane);
signals:
    void changed();

private:
    QPointF m_center{0.5, 0.5};
    double m_zoom{1.0};
};

// One displayed pair. Never retains an editor, active document or graphics item.
class ImageReviewPair final : public QObject {
    Q_OBJECT
    Q_PROPERTY(ReviewViewport* original READ original CONSTANT)
    Q_PROPERTY(ReviewViewport* result READ result CONSTANT)
    Q_PROPERTY(bool linked READ linked WRITE setLinked NOTIFY linkChanged)
    Q_PROPERTY(bool ready READ ready NOTIFY linkChanged)
    Q_PROPERTY(bool originalPinned READ originalPinned WRITE setOriginalPinned NOTIFY comparisonChanged)
    Q_PROPERTY(bool originalOnTop READ originalOnTop NOTIFY comparisonChanged)
    Q_PROPERTY(bool similarAspect READ similarAspect NOTIFY linkChanged)
    Q_PROPERTY(QStringList groups READ groups NOTIFY groupsChanged)
    Q_PROPERTY(QStringList visibleGroups READ visibleGroups NOTIFY labelsChanged)
    Q_PROPERTY(bool showLabels READ showLabels WRITE setShowLabels NOTIFY labelsChanged)
    Q_PROPERTY(QString selectedKey READ selectedKey NOTIFY selectionChanged)
    Q_PROPERTY(QString selectedText READ selectedText NOTIFY selectionChanged)
    Q_PROPERTY(int row READ row NOTIFY selectionChanged)
    Q_PROPERTY(int count READ count NOTIFY labelsChanged)

public:
    ImageReviewPair();
    ReviewViewport* original()
    {
        return &m_original;
    }
    ReviewViewport* result()
    {
        return &m_result;
    }
    bool linked() const
    {
        return m_linked;
    }
    bool hasImage(bool original) const
    {
        return !(original ? m_a : m_b).isEmpty();
    }
    bool ready() const
    {
        return !m_a.isEmpty() && !m_b.isEmpty();
    }
    bool originalPinned() const
    {
        return m_originalPinned;
    }
    bool originalOnTop() const
    {
        return m_originalPinned != m_peeking;
    }
    void setOriginalPinned(bool original);
    Q_INVOKABLE void setPeeking(bool held);
    bool similarAspect() const;
    static bool similarAspect(QSizeF first, QSizeF second);
    void setLinked(bool linked);
    Q_INVOKABLE void setLinkedFrom(bool linked, ReviewViewport* source);
    Q_INVOKABLE void setImageSizes(QSizeF a, QSizeF b, QSizeF pane);
    Q_INVOKABLE void fitWidth(QSizeF pane);
    Q_INVOKABLE void fitView(ReviewViewport* view, QSizeF pane);

    void setLabels(QVector<core::Label> labels, QStringList groups, bool resetFilter = false);
    const QVector<core::Label>& labels() const
    {
        return m_labels;
    }
    QStringList groups() const
    {
        return m_groups;
    }
    QStringList visibleGroups() const
    {
        return m_showLabels ? m_filter : QStringList{};
    }
    bool showLabels() const
    {
        return m_showLabels;
    }
    void setShowLabels(bool show);
    Q_INVOKABLE void setFilter(QStringList groups);
    int count() const
    {
        return static_cast<int>(m_visible.size());
    }
    int row() const
    {
        return m_row;
    }
    int sourceIndex() const
    {
        return m_visible.value(m_row, -1);
    }
    QString selectedKey() const;
    QString selectedText() const;
    Q_INVOKABLE void select(const QString& key);
    Q_INVOKABLE void locate(int row, QSizeF pane = {});

signals:
    void linkChanged();
    void viewportAdjusted();
    void comparisonChanged();
    void groupsChanged();
    void labelsChanged();
    void selectionChanged();

private:
    void syncFrom(const ReviewViewport& source);
    void refreshLabels();
    ReviewViewport m_original;
    ReviewViewport m_result;
    QSizeF m_a, m_b;
    bool m_linked{false};
    bool m_updatingViews{};
    bool m_originalPinned{false};
    bool m_peeking{false};
    QVector<core::Label> m_labels;
    QStringList m_groups, m_filter;
    bool m_showLabels{false};
    QVector<int> m_visible;
    int m_row{-1};
};

} // namespace labelqt::services
