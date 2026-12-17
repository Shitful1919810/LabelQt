#pragma once

#include "core/AppPreferences.h"

#include <QWidget>

class QPushButton;
class QTableWidget;

class GroupStyleEditorWidget final : public QWidget {
    Q_OBJECT

public:
    explicit GroupStyleEditorWidget(QWidget* parent = nullptr);

    void setMarkerDefaults(double markerDiameter, double fontPointSize);
    void loadStyles(const QVector<labelqt::core::LabelGroupStyle>& styles);
    QVector<labelqt::core::LabelGroupStyle> styles() const;

signals:
    void changed();

private:
    void addStyleRow();
    void addStyleRow(const labelqt::core::LabelGroupStyle& style);
    void removeSelectedRows();
    void chooseColor(QPushButton* colorButton);

    QTableWidget* m_table{nullptr};
    double m_defaultMarkerDiameter{20.0};
    double m_defaultFontPointSize{10.0};
};
