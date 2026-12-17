#pragma once

#include "core/AppPreferences.h"
#include <QCoreApplication>
#include <QLabel>

class PreferenceWarningLabel final : public QLabel {
    // Keep the existing translation context for configuration diagnostics.
    Q_DECLARE_TR_FUNCTIONS(MainWindow)

public:
    explicit PreferenceWarningLabel(QWidget* parent);
    void setWarnings(const QVector<labelqt::core::AppPreferenceWarning>& warnings);

private:
    static QString message(const labelqt::core::AppPreferenceWarning& warning);
};
