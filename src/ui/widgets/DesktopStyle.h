#pragma once

#include <oclero/qlementine/style/QlementineStyle.hpp>

namespace labelqt::ui {

// Private to the Widgets adapter. Only ThemeManager constructs this style.
class DesktopStyle final : public oclero::qlementine::QlementineStyle {
public:
    using QlementineStyle::polish;

    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* result) const override;
    void polish(QWidget* widget) override;

    const QColor& comboBoxTextColor(oclero::qlementine::MouseState mouse, oclero::qlementine::Status status,
                                    const QWidget* widget) const override;
    const QColor& toolBarBackgroundColor() const override
    {
        return theme().backgroundColorMain1;
    }
    const QColor& toolBarBorderColor() const override
    {
        return toolBarBackgroundColor();
    }

    // Item view geometry, content and selection must use the same style.
    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget) const override;
    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget) const override;
    QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                           const QWidget* widget) const override;
    QRect subElementRect(SubElement element, const QStyleOption* option, const QWidget* widget) const override;

private:
    void polishThemedWidget(QWidget* widget);
};

} // namespace labelqt::ui
