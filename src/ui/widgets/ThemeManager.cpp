#include "ui/widgets/ThemeManager.h"

#include "core/AppPreferences.h"

#include <QAbstractItemView>
#include <QApplication>
#include <QFile>
#include <QFontInfo>
#include <QFontDatabase>
#include <oclero/qlementine/resources/ResourceInitialization.hpp>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QStyleHints>
#include <QToolButton>

#include <oclero/qlementine/style/QlementineStyle.hpp>
#include <algorithm>

namespace labelqt::ui {
namespace {

// Keep Qt's multiline layout and model-defined colors together with its delegate painting.
// Qlementine's default item layout assumes a single line of text.
class DesktopStyle final : public oclero::qlementine::QlementineStyle {
public:
    using QlementineStyle::polish;

    int styleHint(StyleHint hint, const QStyleOption* option, const QWidget* widget,
                  QStyleHintReturn* result) const override
    {
        if (hint == SH_Menu_FlashTriggeredItem || hint == SH_Menu_FadeOutOnHide)
            return false;
        return QlementineStyle::styleHint(hint, option, widget, result);
    }

    void polish(QWidget* widget) override
    {
        if (auto* menu = qobject_cast<QMenu*>(widget)) {
            // Qlementine 1.6 intercepts releases and replays them after a flash. Keep Qt's
            // original input sequence and only prepare the surface for the painted shadow.
            QCommonStyle::polish(menu);
            menu->setWindowFlags(menu->windowFlags() | Qt::FramelessWindowHint | Qt::NoDropShadowWindowHint);
            menu->setAttribute(Qt::WA_TranslucentBackground);
            return;
        }
        const auto* tool = qobject_cast<QToolButton*>(widget);
        if (tool)
            setAutoIconColor(widget, oclero::qlementine::AutoIconColor::ForegroundColor);
        const auto font = widget->font();
        QlementineStyle::polish(widget);
        if (tool || qobject_cast<QPushButton*>(widget))
            widget->setFont(font);

        // An item view paints the saved value underneath its editor. Qlementine
        // makes text viewports transparent, which exposes both values at once.
        if (auto* editor = qobject_cast<QPlainTextEdit*>(widget)) {
            auto* parent = editor->parentWidget();
            if (parent && qobject_cast<QAbstractItemView*>(parent->parentWidget()))
                editor->viewport()->setAutoFillBackground(true);
        }
    }

    const QColor& comboBoxTextColor(oclero::qlementine::MouseState mouse, oclero::qlementine::Status status,
                                    const QWidget* widget) const override
    {
        if (widget && widget->isEnabled() && widget->testAttribute(Qt::WA_SetPalette) &&
            status == oclero::qlementine::Status::Default)
            return widget->palette().color(QPalette::Text);
        return QlementineStyle::comboBoxTextColor(mouse, status, widget);
    }

    void drawPrimitive(PrimitiveElement element, const QStyleOption* option, QPainter* painter,
                       const QWidget* widget) const override
    {
        // Qt's HighlightedText must be paired with Highlight even after focus moves to an editor.
        if (element == PE_PanelItemViewItem || element == PE_PanelItemViewRow)
            return QCommonStyle::drawPrimitive(element, option, painter, widget);
        QlementineStyle::drawPrimitive(element, option, painter, widget);
    }

    void drawControl(ControlElement element, const QStyleOption* option, QPainter* painter,
                     const QWidget* widget) const override
    {
        if (element == CE_ItemViewItem)
            return QCommonStyle::drawControl(element, option, painter, widget);
        QlementineStyle::drawControl(element, option, painter, widget);
    }

    QSize sizeFromContents(ContentsType type, const QStyleOption* option, const QSize& size,
                           const QWidget* widget) const override
    {
        if (type == CT_ItemViewItem)
            return QCommonStyle::sizeFromContents(type, option, size, widget);
        return QlementineStyle::sizeFromContents(type, option, size, widget);
    }

    QRect subElementRect(SubElement element, const QStyleOption* option, const QWidget* widget) const override
    {
        if (element == SE_ItemViewItemText || element == SE_ItemViewItemDecoration ||
            element == SE_ItemViewItemCheckIndicator || element == SE_ItemViewItemFocusRect)
            return QCommonStyle::subElementRect(element, option, widget);
        return QlementineStyle::subElementRect(element, option, widget);
    }

    const QColor& toolBarBorderColor() const override { return toolBarBackgroundColor(); }
};

bool hasSymbolFont()
{
    // The system style skips Qlementine's font registration.
    static const bool available = [] {
        if (QFontDatabase::hasFamily(QStringLiteral("Inter")))
            return true;
        oclero::qlementine::resources::initializeResources();
        return QFontDatabase::addApplicationFont(
                   QStringLiteral(":/qlementine/resources/fonts/inter/Inter-Regular.ttf")) >= 0;
    }();
    return available;
}
} // namespace

QFont withSymbolFont(QFont font)
{
    if (hasSymbolFont()) {
        auto families = font.families();
        const auto inter = QStringLiteral("Inter");
        if (!families.contains(inter))
            families.append(inter);
        font.setFamilies(families);
    }
    return font;
}

QFont specialSymbolFont(QFont font, int pixelSize)
{
    if (hasSymbolFont()) {
        auto families = font.families();
        families.removeAll(QStringLiteral("Inter"));
        families.prepend(QStringLiteral("Inter"));
        font.setFamilies(families);
    }
    font.setPixelSize(pixelSize);
    return font;
}

void initializeAppearance(core::ApplicationStyle style)
{
    using core::ApplicationStyle;
    if (style == ApplicationStyle::System)
        return;

    // Construction registers the embedded JSON and font resources.
    auto* engine = new DesktopStyle;
    const bool dark = style == ApplicationStyle::QlementineDark ||
                      (style == ApplicationStyle::Qlementine && qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    QFile file(dark ? QStringLiteral(":/qlementine/resources/themes/dark.json")
                    : QStringLiteral(":/qlementine/resources/themes/light.json"));
    if (file.open(QIODevice::ReadOnly)) {
        auto settings = QJsonDocument::fromJson(file.readAll()).object();
        if (!dark) {
            // Use the same disabled foreground for custom-painted controls and Qt palette roles.
            settings.insert(QStringLiteral("secondaryColorDisabled"), QStringLiteral("#767b82"));
            settings.insert(QStringLiteral("secondaryAlternativeColorDisabled"), QStringLiteral("#767b82"));
            settings.insert(QStringLiteral("primaryColorForegroundDisabled"), QStringLiteral("#546b80"));
        }
        settings.insert(QStringLiteral("useSystemFonts"), true);
        settings.insert(QStringLiteral("fontSize"), std::max(14, QFontInfo(qApp->font()).pixelSize()));
        if (auto custom = oclero::qlementine::Theme::fromJsonDoc(QJsonDocument(settings))) {
            // Heading and preference fonts derive their sizes in points, not pixels.
            custom->fontRegular.setPointSizeF(QFontInfo(custom->fontRegular).pointSizeF());
            // Workspace icons also use ButtonText on unfilled surfaces.
            auto& palette = custom->palette;
            for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
                palette.setBrush(group, QPalette::ButtonText, palette.brush(group, QPalette::WindowText));
            engine->setTheme(*custom);
        }
    }
    QApplication::setStyle(engine);
}

} // namespace labelqt::ui
