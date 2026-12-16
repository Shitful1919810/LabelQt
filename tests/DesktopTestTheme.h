#pragma once

#include "core/AppPreferences.h"
#include "ui/widgets/ThemeManager.h"

namespace desktoptest {

// Each CTest process installs one palette before constructing the first widget.
inline labelqt::core::ColorScheme initializeTheme()
{
    using labelqt::core::ColorScheme;
    const auto name = qEnvironmentVariable("LABELQT_TEST_THEME");
    auto scheme = ColorScheme::FollowSystem;
    if (name == "Light")
        scheme = ColorScheme::Light;
    else if (name == "Dark")
        scheme = ColorScheme::Dark;
    else if (!name.isEmpty() && name != "FollowSystem")
        qFatal("Unknown desktop test theme: %s", qPrintable(name));
    labelqt::ui::initializeAppearance(scheme);
    return scheme;
}

} // namespace desktoptest
