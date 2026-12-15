#pragma once
#include <QKeySequence>
#include <QWidget>
class QComboBox;
class QPushButton;
class SpecialSymbolController;
namespace labelqt::core {
class AppPreferences;
}
namespace labelqt::services {
class ImageReviewSession;
}

class ReviewIssuePanel final : public QWidget {
    Q_OBJECT
public:
    ReviewIssuePanel(labelqt::services::ImageReviewSession& session, QWidget* parent);
    ~ReviewIssuePanel() override;
    void setShortcuts(const labelqt::core::AppPreferences& preferences);
    bool handleEditorKey(const QKeyEvent& event);

private:
    QWidget* m_editor;
    SpecialSymbolController* m_symbols;
    QComboBox* m_category;
    QPushButton* m_save;
    QKeySequence m_saveKey, m_nextCategoryKey;
};
