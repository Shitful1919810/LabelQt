#pragma once
#include <QCoreApplication>
class QWidget;
namespace labelqt::services {
class ReviewIntake;
}

class ReviewIntakeDialog {
    Q_DECLARE_TR_FUNCTIONS(ReviewIntakeDialog)
public:
    static void preview(QWidget* parent, labelqt::services::ReviewIntake& intake);
    static void history(QWidget* parent, labelqt::services::ReviewIntake& intake);
};
