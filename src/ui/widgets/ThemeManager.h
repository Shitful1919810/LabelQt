#pragma once

class QFont;

namespace labelqt::core {
enum class ColorScheme;
}

namespace labelqt::ui {

void initializeAppearance(core::ColorScheme scheme);
QFont withSymbolFont(QFont font);
QFont specialSymbolFont(QFont font, int pixelSize);

} // namespace labelqt::ui
