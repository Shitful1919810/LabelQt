#pragma once

#include <QKeySequence>
#include <QWidget>

class QToolButton;
namespace labelqt::services {
class ImageReviewPair;
}

// Single-pane controls. Keep the two input lifetimes separate from the shared image/viewport state.
class ReviewComparisonBar final : public QWidget {
public:
    ReviewComparisonBar(labelqt::services::ImageReviewPair& pair, QWidget* parent);
    ~ReviewComparisonBar() override;
    void setShortcut(const QKeySequence& shortcut);
    void cancelHold();

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void hideEvent(QHideEvent* event) override;

private:
    void updateButtons();
    labelqt::services::ImageReviewPair& m_pair;
    QToolButton *m_swap, *m_hold;
    QKeySequence m_shortcut;
    bool m_keyDown{false};
};
