#pragma once
#include <QWidget>
namespace labelqt::services {
class ImageReviewSession;
}

class ReviewIssuePanel final : public QWidget {
    Q_OBJECT
public:
    ReviewIssuePanel(labelqt::services::ImageReviewSession& session, QWidget* parent);
    ~ReviewIssuePanel() override;
    bool editing() const;

private:
    QWidget* m_editor;
};
