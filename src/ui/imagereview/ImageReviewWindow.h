#pragma once

#include "ReviewPreviewLoader.h"
#include "core/AppPreferences.h"
#include "core/Project.h"
#include "services/imagereview/ImageReviewSession.h"
#include <QDialog>

class ReviewCanvas;
class QCheckBox;
class QLabel;
class QVBoxLayout;
class GroupFilterComboBox;

class ImageReviewWindow final : public QDialog {
    Q_OBJECT
public:
    explicit ImageReviewWindow(const labelqt::core::AppPreferences& preferences, QWidget* parent = nullptr);
    ~ImageReviewWindow() override;
    void openImages(bool original, const QStringList& paths);
#ifdef LABELQT_DESKTOP_ARCHIVES
    void openArchive(bool original, const QString& path);
#endif
    void setProjectAvailable(bool available);
    void setProject(const labelqt::core::Project& project, int index);

signals:
    void projectPageRequested();

private:
    struct Pane {
        ReviewCanvas* canvas{};
        QLabel* title{};
        ReviewPreviewLoader loader;
        QString loadedPath;
        QByteArray loadedDigest;
    };
    enum class Input { Files, Directory, Archive };
    void chooseImage(bool original, Input input);
    void setupNavigation(QVBoxLayout* layout);
    void pairPages();
    void chooseRecord(bool save);
    void load(Pane& pane, const labelqt::services::ReviewPage* page);
    void updateSizes();
    void refreshLabels();
    void refreshTools();

    labelqt::services::ImageReviewSession m_session;
    labelqt::services::ImageReviewPair& m_pair;
    const QVector<labelqt::core::LabelGroupStyle> m_styles;
    Pane m_a, m_b;
    QCheckBox *m_linked, *m_showLabels;
    GroupFilterComboBox* m_filter;
    QPushButton *m_previous, *m_next, *m_projectPage;
    QLabel *m_counter, *m_warning;
};
