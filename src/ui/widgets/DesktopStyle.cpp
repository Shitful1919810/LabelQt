#include "DesktopStyle.h"

#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QComboBox>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QTabBar>
#include <QTextEdit>
#include <QToolButton>

namespace labelqt::ui {
namespace {

bool isComboPopup(const QWidget* widget)
{
    return widget && widget->windowType() == Qt::Popup && qobject_cast<const QComboBox*>(widget->parentWidget());
}

void preparePopupSurface(QWidget* popup)
{
    popup->setWindowFlags(popup->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
    popup->setAttribute(Qt::WA_TranslucentBackground);
}

// Qlementine 1.6 installs event filters during polish. For controls where
// those filters change input or sizing, opt into Qt's handling from the start.
bool needsQtInput(QWidget* widget)
{
    // Combo filters replace the delegate, content policy and popup width.
    if (qobject_cast<QComboBox*>(widget))
        return true;

    // Preserve wheel input on unfocused controls and horizontal tab bars.
    if (qobject_cast<QTabBar*>(widget) || qobject_cast<QAbstractSpinBox*>(widget))
        return true;
    if (qobject_cast<QAbstractSlider*>(widget))
        return !qobject_cast<QScrollBar*>(widget);

    // setFocusPolicy propagates to the proxy even if the button already has
    // NoFocus. Restoring the button afterwards cannot restore the editor.
    return widget->focusProxy() && qobject_cast<QAbstractButton*>(widget);
}

void protectEditorBackground(QWidget* widget)
{
    if (!qobject_cast<QPlainTextEdit*>(widget) && !qobject_cast<QTextEdit*>(widget))
        return;
    auto* viewport = widget->parentWidget();
    auto* view = viewport ? qobject_cast<QAbstractItemView*>(viewport->parentWidget()) : nullptr;
    // The delegate still paints saved text under an inline editor. Other
    // editors (including canvas overlays) keep their own background policy.
    if (view && view->viewport() == viewport)
        static_cast<QAbstractScrollArea*>(widget)->viewport()->setAutoFillBackground(true);
}

} // namespace

void DesktopStyle::polishThemedWidget(QWidget* widget)
{
    // Qlementine adds focus frames and hover effects but also rewrites focus
    // policies and button fonts. Keep the application's interaction choices.
    const auto focus = widget->focusPolicy();
    const auto font = widget->font();
    QlementineStyle::polish(widget);
    if (widget->focusPolicy() != focus)
        widget->setFocusPolicy(focus);
    if (qobject_cast<QToolButton*>(widget) || qobject_cast<QPushButton*>(widget))
        widget->setFont(font);
}

int DesktopStyle::styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                            QStyleHintReturn* result) const
{
    switch (hint) {
    case SH_ComboBox_Popup: // Menu mode ignores maxVisibleItems.
    case SH_Menu_FlashTriggeredItem:
    case SH_Menu_FadeOutOnHide:
        return false;
    case SH_ItemView_ActivateItemOnSingleClick:
    case SH_ComboBox_AllowWheelScrolling:
        return QCommonStyle::styleHint(hint, option, widget, result);
    default:
        return QlementineStyle::styleHint(hint, option, widget, result);
    }
}

void DesktopStyle::polish(QWidget* widget)
{
    if (qobject_cast<QToolButton*>(widget))
        setAutoIconColor(widget, oclero::qlementine::AutoIconColor::ForegroundColor);

    // Menus must receive the original release, not a replay after an animation.
    if (qobject_cast<QMenu*>(widget)) {
        QCommonStyle::polish(widget);
        preparePopupSurface(widget);
        return;
    }
    if (auto* view = qobject_cast<QAbstractItemView*>(widget); view && isComboPopup(view->parentWidget())) {
        QCommonStyle::polish(view);
        preparePopupSurface(view->parentWidget());
        view->viewport()->setAutoFillBackground(false);
        return;
    }
    if (needsQtInput(widget)) {
        QCommonStyle::polish(widget);
        widget->setAttribute(Qt::WA_Hover);
        return;
    }
    polishThemedWidget(widget);
    protectEditorBackground(widget);
}

const QColor& DesktopStyle::comboBoxTextColor(oclero::qlementine::MouseState mouse, oclero::qlementine::Status status,
                                              const QWidget* widget) const
{
    if (widget && widget->isEnabled() && widget->testAttribute(Qt::WA_SetPalette) &&
        status == oclero::qlementine::Status::Default)
        return widget->palette().color(QPalette::Text);
    return QlementineStyle::comboBoxTextColor(mouse, status, widget);
}

void DesktopStyle::drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                                 const QWidget* widget) const
{
    // Qt's HighlightedText must be paired with Highlight even after focus moves to an editor.
    if (element == PE_PanelItemViewItem || element == PE_PanelItemViewRow)
        return QCommonStyle::drawPrimitive(element, option, painter, widget);
    QlementineStyle::drawPrimitive(element, option, painter, widget);
}

void DesktopStyle::drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                               const QWidget* widget) const
{
    // Qt requests a frame in list mode. Paint the themed panel and shadow
    // together on the translucent popup surface.
    if (element == CE_ShapedFrame && isComboPopup(widget))
        return QlementineStyle::drawPrimitive(PE_PanelMenu, option, painter, widget);
    if (element == CE_ItemViewItem)
        return QCommonStyle::drawControl(element, option, painter, widget);
    QlementineStyle::drawControl(element, option, painter, widget);
}

QSize DesktopStyle::sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                                     const QWidget* widget) const
{
    if (type == CT_ItemViewItem)
        return QCommonStyle::sizeFromContents(type, option, size, widget);
    return QlementineStyle::sizeFromContents(type, option, size, widget);
}

QRect DesktopStyle::subElementRect(SubElement element, const QStyleOption* option, const QWidget* widget) const
{
    if (element == SE_ItemViewItemText || element == SE_ItemViewItemDecoration ||
        element == SE_ItemViewItemCheckIndicator || element == SE_ItemViewItemFocusRect)
        return QCommonStyle::subElementRect(element, option, widget);
    return QlementineStyle::subElementRect(element, option, widget);
}

} // namespace labelqt::ui
