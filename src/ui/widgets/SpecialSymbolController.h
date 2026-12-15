#pragma once

#include "core/AppPreferences.h"
#include <QObject>
#include <QPointer>

class QFont;
class QKeyEvent;
class QPlainTextEdit;
class QToolButton;
class SpecialSymbolPopup;

class SpecialSymbolController final : public QObject {
    Q_OBJECT
public:
    explicit SpecialSymbolController(QWidget* parent);
    ~SpecialSymbolController() override;
    void setPreferences(const labelqt::core::AppPreferences& preferences);
    void attach(QPlainTextEdit* editor);
    QToolButton* button() const;
    bool contains(const QWidget* widget) const;
    void dismiss();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void toggle();
    void insert(int index);
    bool handleKey(QKeyEvent* event);
    bool editable() const;
    QToolButton* m_button;
    QPointer<QPlainTextEdit> m_target;
    QPointer<SpecialSymbolPopup> m_popup;
    QVector<labelqt::core::SpecialSymbol> m_entries;
    QKeySequence m_picker;
    bool m_composing{false};
};

QString specialSymbolName(const labelqt::core::SpecialSymbol& entry);
QFont specialSymbolFont(QFont base, int pixelSize);
