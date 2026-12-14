#pragma once
#include <QKeySequence>
#include <QWidget>
class QComboBox;
class QPushButton;
namespace labelqt::services {
class ImageReviewSession;
}

class ReviewIssuePanel final : public QWidget {
    Q_OBJECT
public:
    ReviewIssuePanel(labelqt::services::ImageReviewSession& session, QWidget* parent);
    ~ReviewIssuePanel() override;
    void setShortcuts(const QKeySequence& save, const QKeySequence& nextCategory);
    bool handleEditorKey(const QKeyEvent& event);

private:
    QWidget* m_editor;
    QComboBox* m_category;
    QPushButton* m_save;
    QKeySequence m_saveKey, m_nextCategoryKey;
};
