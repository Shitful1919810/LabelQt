#include "ui/widgets/ThemeManager.h"

#include "core/AppPreferences.h"
#include "ui/widgets/DesktopStyle.h"

#include <QApplication>
#include <QFile>
#include <QFontInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QStyleHints>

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
    const auto setTone = [&](const char* key, const char* light, const char* dim) {
        settings.insert(QLatin1String(key), QLatin1String(dark ? dim : light));
    };
    setTone("backgroundColorMain1", "#ffffff", "#212530");
    setTone("backgroundColorMain2", "#f4f6fa", "#292e3b");
    setTone("backgroundColorMain3", "#dce1ea", "#3a4150");
    setTone("backgroundColorMain4", "#e1e6f0", "#3e4659");
    setTone("backgroundColorTabBar", "#e7ebf3", "#353d50");
    setTone("backgroundColorWorkspace", "#d9dfea", "#151922");
    setTone("borderColor", "#dce1ea", "#41495d");
    setTone("secondaryColor", "#1d273b", "#ebeff9");
    setTone("secondaryAlternativeColor", "#58677f", "#adb9d0");
    setTone("neutralColor", "#e9edf5", "#363e50");
    setTone("neutralColorHovered", "#dfe6f5", "#424d63");
    setTone("neutralColorPressed", "#d2daf0", "#495577");
    setTone("primaryAlternativeColor", "#354fbe", "#adbeff");
    settings["primaryColor"] = "#425bd2";
    settings["primaryColorHovered"] = "#526de4";
    settings["primaryColorPressed"] = "#3047b2";
    settings["focusColor"] = "#516be555";
    settings["borderRadius"] = 6;
    settings["spacing"] = 7;
    const auto fontSize = std::max(14, QFontInfo(qApp->font()).pixelSize());
    settings["controlHeightLarge"] = std::max(30, fontSize + 14);
    settings["controlHeightMedium"] = std::max(26, fontSize + 10);
    if (!dark) {
        // Use the same disabled foreground for custom-painted controls and Qt palette roles.
        settings.insert(QStringLiteral("secondaryColorDisabled"), QStringLiteral("#767b82"));
        settings.insert(QStringLiteral("secondaryAlternativeColorDisabled"), QStringLiteral("#767b82"));
        settings.insert(QStringLiteral("primaryColorForegroundDisabled"), QStringLiteral("#546b80"));
    }
    settings.insert(QStringLiteral("useSystemFonts"), true);
    settings.insert(QStringLiteral("fontSize"), fontSize);
    auto theme = oclero::qlementine::Theme::fromJsonDoc(QJsonDocument(settings));
    if (!theme)
        return std::nullopt;

    // Heading and preference fonts derive their sizes in points, not pixels.
    theme->fontRegular.setPointSizeF(QFontInfo(theme->fontRegular).pointSizeF());
    // Workspace icons also use ButtonText on unfilled surfaces.
    auto& palette = theme->palette;
    for (auto group : {QPalette::Active, QPalette::Inactive}) {
        palette.setColor(group, QPalette::PlaceholderText, theme->secondaryAlternativeColor);
        palette.setColor(group, QPalette::Base, theme->backgroundColorMain1);
        palette.setColor(group, QPalette::AlternateBase, theme->backgroundColorMain2);
        palette.setColor(group, QPalette::Midlight, theme->backgroundColorWorkspace);
    }
    for (auto group : {QPalette::Active, QPalette::Inactive, QPalette::Disabled})
        palette.setBrush(group, QPalette::ButtonText, palette.brush(group, QPalette::WindowText));
    return theme;
}

} // namespace

QFont withSymbolFont(QFont font)
{
    auto families = font.families();
    if (!families.contains(QStringLiteral("Inter")))
        families.append(QStringLiteral("Inter"));
    font.setFamilies(families);
    return font;
}

QFont specialSymbolFont(QFont font, int pixelSize)
{
    auto families = font.families();
    families.removeAll(QStringLiteral("Inter"));
    families.prepend(QStringLiteral("Inter"));
    font.setFamilies(families);
    font.setPixelSize(pixelSize);
    return font;
}

void initializeAppearance(core::ColorScheme scheme)
{
    using core::ColorScheme;

    // Construction registers the embedded JSON and font resources.
    auto* engine = new DesktopStyle;
    const bool dark = scheme == ColorScheme::Dark || (scheme == ColorScheme::FollowSystem &&
                                                      qApp->styleHints()->colorScheme() == Qt::ColorScheme::Dark);
    if (const auto theme = desktopTheme(dark))
        engine->setTheme(*theme);
    QApplication::setStyle(engine);
}

} // namespace labelqt::ui
