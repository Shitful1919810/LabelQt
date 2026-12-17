#pragma once

#include "ReviewCanvas.h"
#include "ReviewPreviewLoader.h"
#include "core/AppPreferences.h"
#include "core/Project.h"
#include "services/imagereview/ImageReviewSession.h"
#include <QDialog>

class ReviewIssuePanel;
class ReviewComparisonBar;
class QCheckBox;
class QLabel;
class QVBoxLayout;
class QToolButton;
class QHBoxLayout;
class ReviewPageSidebar;
class GroupFilterComboBox;

class ImageReviewWindow final : public QDialog {
    Q_OBJECT
public:
    explicit ImageReviewWindow(const labelqt::core::AppPreferences& preferences, QWidget* parent = nullptr,
                               const QString& storage = {});
    ~ImageReviewWindow() override;
    void openImages(bool original, const QStringList& paths);
#ifdef LABELQT_DESKTOP_ARCHIVES
    void openArchive(bool original, const QString& path);
#endif
    void begin(const labelqt::core::Project& project, int index);
    void setProjectAvailable(bool available);
    void applyShortcuts(const labelqt::core::AppPreferences& preferences);
    void setProject(const labelqt::core::Project& project, int index);

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void reject() override;
    void hideEvent(QHideEvent* event) override;
    void resizeEvent(QResizeEvent* event) override;

signals:
    void projectPageRequested();

private:
    struct Pane {
        QWidget* panel{};
        ReviewCanvas* canvas{};
        QLabel* title{};
        ReviewPreviewLoader loader;
        QString loadedPath;
        QByteArray loadedDigest;
    };
    enum class Input { Files, Directory, Archive };
    void chooseImage(bool original, Input input, bool revision = false);
    void updateMarkCaption();
    void setupToolbar(QVBoxLayout* layout);
    void setupPane(QHBoxLayout* panes, Pane& pane, const labelqt::core::AppPreferences& preferences);
    void setupNavigation(QVBoxLayout* layout);
    void updatePanes();
    bool showingOriginal() const;
    void changeZoom(double factor);
    void updateZoom();
    Pane& primaryPane();
    void chooseRecord(bool save);
    void load(Pane& pane, const labelqt::services::ReviewPage* page);
    void updateSizes();
    void refreshLabels();
    void refreshTools();

    labelqt::services::ImageReviewSession m_session;
    labelqt::services::ImageReviewPair& m_pair;
    const QVector<labelqt::core::LabelGroupStyle> m_styles;
    bool m_remember{};
    ReviewPanGesture m_pan;
    Pane m_a, m_b;
    ReviewPageSidebar* m_sidebar;
    ReviewIssuePanel* m_issues;
    QToolButton *m_pages, *m_split, *m_linked, *m_fit, *m_previous, *m_next;
    struct Binding {
        QToolButton* button{};
        QKeySequence sequence;
    };
    Binding m_markIssue, m_previousPage, m_nextPage;
    ReviewComparisonBar* m_comparison;
    QCheckBox* m_showLabels;
    GroupFilterComboBox* m_filter;
    QAction* m_projectPage;
    QLabel *m_counter, *m_warning, *m_zoom;
};
