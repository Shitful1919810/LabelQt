#pragma once
#include <QCoreApplication>

class QWidget;
namespace labelqt::services {
class ImageReviewSession;
}

class ReviewReportDialog {
    Q_DECLARE_TR_FUNCTIONS(ReviewReportDialog)
public:
    static void open(QWidget* parent, labelqt::services::ImageReviewSession& session);
};
