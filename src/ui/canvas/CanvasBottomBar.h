#pragma once

#include <QWidget>

class QLabel;
class QPushButton;
class QComboBox;
class QSlider;
class QToolButton;
class PageSelectorComboBox;

class CanvasBottomBar final : public QWidget {
    Q_OBJECT

public:
    explicit CanvasBottomBar(QWidget* parent = nullptr);

    void resizeEvent(QResizeEvent* event) override;
    QWidget* modeBar() const
    {
        return m_modeBar;
    }
    QSlider* zoomSlider() const noexcept;
    QToolButton* labelModeButton() const noexcept;
    QToolButton* selectionModeButton() const noexcept;
    QComboBox* insertGroupComboBox() const noexcept;
    QPushButton* previousButton() const noexcept;
    QPushButton* nextButton() const noexcept;
    PageSelectorComboBox* imageComboBox() const noexcept;
    QLabel* pageSourceLabel() const noexcept;

signals:
    void zoomRequested(int percent);
    void panAxesChanged(Qt::Orientations axes);
    void fitRequested(bool widthOnly);
    void addGroupRequested();
    void removeGroupRequested();

private:
    QLabel* m_insertCaption{};
    QToolButton* m_panMenu{};
    QToolButton* m_zoomMenu{};
    QToolButton* m_zoomIn{};
    QToolButton* m_zoomOut{};
    QWidget* m_modeBar{nullptr};
    QSlider* m_zoomSlider{nullptr};
    QToolButton* m_labelModeButton{nullptr};
    QToolButton* m_selectionModeButton{nullptr};
    QComboBox* m_insertGroupComboBox{nullptr};
    QPushButton* m_previousButton{nullptr};
    QPushButton* m_nextButton{nullptr};
    PageSelectorComboBox* m_imageComboBox{nullptr};
    QLabel* m_pageSourceLabel{nullptr};
};
