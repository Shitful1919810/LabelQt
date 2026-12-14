#pragma once
#include <QWidget>

namespace labelqt::services {
class ImageReviewSession;
}

class ReviewPageSidebar final : public QWidget {
    Q_OBJECT
public:
    explicit ReviewPageSidebar(labelqt::services::ImageReviewSession& session, QWidget* parent);
};
