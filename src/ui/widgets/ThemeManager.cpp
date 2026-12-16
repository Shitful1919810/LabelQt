#include "ui/widgets/ThemeManager.h"

#include "core/AppPreferences.h"
#include "ui/widgets/DesktopStyle.h"

#include <QApplication>
#include <QFile>
#include <QFontDatabase>
#include <QFontInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStyleHints>
#include <oclero/qlementine/resources/ResourceInitialization.hpp>

#include <algorithm>
#include <optional>

namespace labelqt::ui {
namespace {

std::optional<oclero::qlementine::Theme> desktopTheme(bool dark)
{
    QFile file(dark ? QStringLiteral(":/qlementine/resources/themes/dark.json")
                    : QStringLiteral(":/qlementine/resources/themes/light.json"));
    if (!file.open(QIODevice::ReadOnly))
        return std::nullopt;

    auto settings = QJsonDocument::fromJson(file.readAll()).object();
    if (!dark) {
        // Use the same disabled foreground for custom-painted controls and Qt palette roles.
        settings.insert(QStringLiteral("secondaryColorDisabled"), QStringLiteral("#767b82"));
        settings.insert(QStringLiteral("secondaryAlternativeColorDisabled"), QStringLiteral("#767b82"));
        settings.insert(QStringLiteral("primaryColorForegroundDisabled"), QStringLiteral("#546b80"));
    }
    settings.insert(QStringLiteral("useSystemFonts"), true);
    settings.insert(QStringLiteral("fontSize"), std::max(14, QFontInfo(qApp->font()).pixelSize()));
    auto theme = oclero::qlementine::Theme::fromJsonDoc(QJsonDocument(settings));
    if (!theme)
        return std::nullopt;

    // Heading and preference fonts derive their sizes in points, not pixels.
    theme->fontRegular.setPointSizeF(QFontInfo(theme->fontRegular).pointSizeF());
    // Workspace icons also use ButtonText on unfilled surfaces.
    auto& palette = theme->palette;
    for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
        palette.setBrush(group, QPalette::ButtonText, palette.brush(group, QPalette::WindowText));
    return theme;
}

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
    if (const auto theme = desktopTheme(dark))
        engine->setTheme(*theme);
    QApplication::setStyle(engine);
}

} // namespace labelqt::ui
