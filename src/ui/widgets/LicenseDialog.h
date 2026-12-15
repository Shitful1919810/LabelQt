#pragma once

#include <QDialog>

namespace labelqt::ui {

class LicenseDialog final : public QDialog {
    Q_OBJECT

public:
    explicit LicenseDialog(QWidget* parent = nullptr);
    static QByteArray licenseText();
};

} // namespace labelqt::ui
