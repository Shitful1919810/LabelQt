#pragma once

#include <QDialog>
#include <QString>

class QLabel;
class QProgressBar;
class QPushButton;
class QTextEdit;

class AutomationRunDialog final : public QDialog {
    Q_OBJECT

public:
    explicit AutomationRunDialog(const QString& scriptName, QWidget* parent = nullptr);
    ~AutomationRunDialog() override;

    void appendStandardOutput(const QString& text);
    void appendStandardError(const QString& text);
    void setFinished(bool success);
    void setCanceling();
    void reject() override;

signals:
    void cancelRequested();

protected:
    void closeEvent(QCloseEvent* event) override;

private:
    void appendText(const QString& text, const QColor& color);

    QProgressBar* m_activity{nullptr};
    QLabel* m_statusLabel{nullptr};
    QTextEdit* m_logEdit{nullptr};
    QPushButton* m_cancelButton{nullptr};
    QPushButton* m_closeButton{nullptr};
    bool m_finished{false};
    bool m_previousLogCharacterWasCarriageReturn{false};
};
