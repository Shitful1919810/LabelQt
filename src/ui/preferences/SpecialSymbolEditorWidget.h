#pragma once

#include "core/AppPreferences.h"
#include <QWidget>

class QKeySequenceEdit;
class QTableWidget;

class SpecialSymbolEditorWidget final : public QWidget {
    Q_OBJECT
public:
    explicit SpecialSymbolEditorWidget(QWidget* parent);
    void load(const labelqt::core::AppPreferencesValues& values);
    void writeTo(labelqt::core::AppPreferencesValues& values) const;
    QString validationError(const labelqt::core::AppPreferences& draft) const;

signals:
    void changed();

private:
    void appendEntry(const labelqt::core::SpecialSymbol& entry);
    void setEntries(const QVector<labelqt::core::SpecialSymbol>& entries);
    void moveRow(int delta);
    QKeySequenceEdit* m_picker;
    QTableWidget* m_table;
};
