#pragma once

#include <QHash>
#include <QPointer>
#include <QWidget>

class QLabel;
class QListWidget;
class PageOrderListModel;
class PageThumbnailView;
class QPushButton;
class QStackedLayout;
class QStandardItemModel;

// Candidate choices stay local until the user queues them in the shared page draft.
class PageRepairPanel final : public QWidget {
    Q_OBJECT
public:
    PageRepairPanel(PageOrderListModel* pages, QWidget* parent);
    ~PageRepairPanel() override;
    QWidget* inspector() const
    {
        return m_inspector;
    }
    bool hasUnqueuedChoices() const
    {
        return !m_selected.isEmpty();
    }
    void refresh(int preferredSource = -1);
    void browse(bool folder, QVector<int> sources = {});
    void matchFolder(const QString& folder, QVector<int> sources);

private:
    int currentSource() const;
    void showCandidates();
    void updateInspector();
    void queueChoices();

    PageOrderListModel* m_pages;
    QPointer<QWidget> m_inspector;
    QStackedLayout* m_views;
    QListWidget* m_missing;
    PageThumbnailView* m_tiles;
    QStandardItemModel* m_candidates;
    QLabel *m_title, *m_source, *m_choice, *m_summary;
    QPointer<QPushButton> m_queue;
    QPushButton* m_assign;
    QHash<int, QStringList> m_options;
    QHash<int, QString> m_selected;
};
