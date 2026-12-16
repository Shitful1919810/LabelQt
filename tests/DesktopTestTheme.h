#pragma once

#include "core/AppPreferences.h"
#include "ui/widgets/ThemeManager.h"

namespace desktoptest {

// Each CTest process installs one style before constructing the first widget.
inline labelqt::core::ApplicationStyle initializeTheme()
{
    using labelqt::core::ApplicationStyle;
    const auto name = qEnvironmentVariable("LABELQT_TEST_THEME");
    auto style = ApplicationStyle::System;
    if (name == "Light")
        style = ApplicationStyle::QlementineLight;
    else if (name == "Dark")
        style = ApplicationStyle::QlementineDark;
    else if (!name.isEmpty() && name != "System")
        qFatal("Unknown desktop test theme: %s", qPrintable(name));
    labelqt::ui::initializeAppearance(style);
    return style;
}

} // namespace desktoptest
