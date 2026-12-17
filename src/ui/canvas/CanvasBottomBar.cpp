#include "ui/canvas/CanvasBottomBar.h"

#include "ui/project/PageSelectorComboBox.h"

#include "ui/widgets/WorkspaceTools.h"

#include <QActionGroup>
#include <QButtonGroup>
#include <QComboBox>
#include <QHBoxLayout>
#include <QMenu>
#include <QPushButton>
#include <QSlider>
#include <QStyle>
#include <QToolButton>

CanvasBottomBar::CanvasBottomBar(QWidget* parent) : QWidget(parent), m_modeBar(new QWidget(parent))
{
    auto* modes = new QHBoxLayout(m_modeBar);
    modes->setContentsMargins(10, 5, 10, 5);
    modes->setSpacing(4);
    auto* group = new QButtonGroup(m_modeBar);
    m_labelModeButton = workspaceui::tool(m_modeBar, "map-pin", tr("Label mode"));
    m_selectionModeButton = workspaceui::tool(m_modeBar, "square-dashed-mouse-pointer", tr("Selection mode"));
    for (auto* mode : {m_labelModeButton, m_selectionModeButton}) {
        mode->setCheckable(true);
        group->addButton(mode);
        modes->addWidget(mode);
    }
    m_labelModeButton->setChecked(true);
    m_labelModeButton->setText(tr("Label"));
    m_selectionModeButton->setText(tr("Select"));
    modes->addWidget(workspaceui::divider(m_modeBar));
    m_insertCaption = new QLabel(tr("Insert group"), m_modeBar);
    modes->addWidget(m_insertCaption);
    m_insertGroupComboBox = new QComboBox(m_modeBar);
    m_insertGroupComboBox->setAccessibleName(tr("Insert group"));
    m_insertGroupComboBox->setToolTip(tr("Insert group"));
    m_insertGroupComboBox->setMinimumWidth(90);
    m_insertGroupComboBox->setMaximumWidth(168);
    m_insertGroupComboBox->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    modes->addWidget(m_insertGroupComboBox, 1);
    auto* add = workspaceui::tool(m_modeBar, "plus", tr("Add group"));
    auto* remove = workspaceui::tool(m_modeBar, "minus", tr("Remove selected group"));
    modes->addWidget(add);
    modes->addWidget(remove);
    m_pageSourceLabel = new workspaceui::Caption(m_modeBar);
    modes->addStretch();
    modes->addWidget(m_pageSourceLabel, 1);
    connect(add, &QToolButton::clicked, this, &CanvasBottomBar::addGroupRequested);
    connect(remove, &QToolButton::clicked, this, &CanvasBottomBar::removeGroupRequested);

    auto* navigation = new QHBoxLayout(this);
    navigation->setContentsMargins(10, 5, 10, 5);
    navigation->setSpacing(4);
    m_zoomOut = workspaceui::tool(this, "minus", tr("Zoom out"));
    m_zoomIn = workspaceui::tool(this, "plus", tr("Zoom in"));
    navigation->addWidget(m_zoomOut);
    m_zoomSlider = new QSlider(Qt::Horizontal, this);
    m_zoomSlider->setRange(10, 400);
    m_zoomSlider->setValue(100);
    m_zoomSlider->setMinimumWidth(80);
    m_zoomSlider->setMaximumWidth(150);
    m_zoomSlider->setSingleStep(10);
    m_zoomSlider->setToolTip(tr("Zoom"));
    m_zoomSlider->setAccessibleName(tr("Zoom"));
    navigation->addWidget(m_zoomSlider);
    connect(m_zoomSlider, &QSlider::valueChanged, this, &CanvasBottomBar::zoomRequested);
    navigation->addWidget(m_zoomIn);
    connect(m_zoomOut, &QToolButton::clicked, m_zoomSlider,
            [slider = m_zoomSlider] { slider->triggerAction(QAbstractSlider::SliderSingleStepSub); });
    connect(m_zoomIn, &QToolButton::clicked, m_zoomSlider,
            [slider = m_zoomSlider] { slider->triggerAction(QAbstractSlider::SliderSingleStepAdd); });
    m_zoomMenu = workspaceui::tool(this, "zoom-in", tr("Zoom"));
    auto* zoom = new QMenu(m_zoomMenu);
    zoom->addAction(tr("Fit window"), this, [this] { emit fitRequested(false); });
    zoom->addAction(tr("Fit width"), this, [this] { emit fitRequested(true); });
    zoom->addSeparator();
    for (int percent : {25, 50, 75, 100, 150, 200, 300, 400})
        zoom->addAction(QString::number(percent) + '%', this, [this, percent] {
            // A preset also exits automatic fitting when the displayed percentage already matches.
            if (m_zoomSlider->value() == percent)
                emit zoomRequested(percent);
            else
                m_zoomSlider->setValue(percent);
        });
    m_zoomMenu->setMenu(zoom);
    m_zoomMenu->setPopupMode(QToolButton::InstantPopup);
    navigation->addWidget(m_zoomMenu);

    m_panMenu = workspaceui::tool(this, "move", tr("Pan direction"));
    m_panMenu->setObjectName("panDirection");
    m_panMenu->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(m_panMenu);
    m_panMenu->setMenu(menu);
    auto* directions = new QActionGroup(menu);
    auto addDirection = [this, menu, directions](Qt::Orientations axes, const QString& text, const QIcon& icon) {
        auto* action = menu->addAction(icon, text);
        directions->addAction(action);
        action->setCheckable(true);
        connect(action, &QAction::toggled, this, [this, action, axes](bool checked) {
            if (!checked)
                return;
            m_panMenu->setIcon(action->icon());
            const auto hint = tr("Pan direction") + QStringLiteral(" · ") + action->text();
            m_panMenu->setAccessibleName(hint);
            m_panMenu->setToolTip(hint);
            emit panAxesChanged(axes);
        });
        return action;
    };
    const auto horizontal = workspaceui::icon("arrow-left-right", palette());
    const QIcon vertical(horizontal.pixmap(48).transformed(QTransform().rotate(90)));
    addDirection(Qt::Horizontal | Qt::Vertical, tr("Free pan"), m_panMenu->icon())->setChecked(true);
    addDirection(Qt::Vertical, tr("Vertical only"), vertical);
    addDirection(Qt::Horizontal, tr("Horizontal only"), horizontal);
    navigation->addWidget(m_panMenu);

    auto pageButton = [this](QStyle::StandardPixmap arrow, const QString& text) {
        auto* button = new QPushButton(style()->standardIcon(arrow), {}, this);
        button->setFixedSize(40, 32);
        button->setToolTip(text);
        button->setAccessibleName(text);
        return button;
    };
    m_previousButton = pageButton(QStyle::SP_ArrowLeft, tr("Previous"));
    m_nextButton = pageButton(QStyle::SP_ArrowRight, tr("Next"));
    m_imageComboBox = new PageSelectorComboBox(this);
    m_imageComboBox->setAccessibleName(tr("Page"));
    m_imageComboBox->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    auto* file = new workspaceui::Caption(this);
    file->setObjectName("pageFileName");
    file->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    navigation->addWidget(file, 1);
    navigation->addWidget(m_previousButton);
    navigation->addWidget(m_imageComboBox);
    navigation->addWidget(m_nextButton);
    connect(m_imageComboBox, &QComboBox::currentIndexChanged, file, [file, pages = m_imageComboBox] {
        const auto name = pages->currentData().toString();
        file->setText(name);
        file->setToolTip(name);
        pages->setAccessibleDescription(name);
    });
}

void CanvasBottomBar::resizeEvent(QResizeEvent* event)
{
    QWidget::resizeEvent(event);
    const auto space = width();
    const int pageWidth = m_previousButton->width() + m_nextButton->width() + m_imageComboBox->sizeHint().width();
    const int zoomWidth = m_zoomIn->sizeHint().width() + m_zoomOut->sizeHint().width() +
                          m_zoomMenu->sizeHint().width() + m_panMenu->sizeHint().width() +
                          m_zoomSlider->minimumWidth();
    const bool showSlider = space >= pageWidth + zoomWidth + 9 * layout()->spacing();
    for (auto* widget :
         {static_cast<QWidget*>(m_zoomSlider), static_cast<QWidget*>(m_zoomOut), static_cast<QWidget*>(m_zoomIn)})
        widget->setVisible(showSlider);
    const bool captions =
        space >= 380 + m_insertCaption->sizeHint().width() +
                     fontMetrics().horizontalAdvance(m_selectionModeButton->text() + m_labelModeButton->text());
    m_insertCaption->setVisible(captions);
    for (auto* mode : {m_labelModeButton, m_selectionModeButton})
        mode->setToolButtonStyle(captions || mode->icon().isNull() ? Qt::ToolButtonTextBesideIcon
                                                                   : Qt::ToolButtonIconOnly);
}

QSlider* CanvasBottomBar::zoomSlider() const noexcept
{
    return m_zoomSlider;
}

QToolButton* CanvasBottomBar::labelModeButton() const noexcept
{
    return m_labelModeButton;
}

QToolButton* CanvasBottomBar::selectionModeButton() const noexcept
{
    return m_selectionModeButton;
}

QComboBox* CanvasBottomBar::insertGroupComboBox() const noexcept
{
    return m_insertGroupComboBox;
}

QPushButton* CanvasBottomBar::previousButton() const noexcept
{
    return m_previousButton;
}

QPushButton* CanvasBottomBar::nextButton() const noexcept
{
    return m_nextButton;
}

PageSelectorComboBox* CanvasBottomBar::imageComboBox() const noexcept
{
    return m_imageComboBox;
}

QLabel* CanvasBottomBar::pageSourceLabel() const noexcept
{
    return m_pageSourceLabel;
}
