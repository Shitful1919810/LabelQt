#pragma once

class QFont;

namespace labelqt::core {
enum class ApplicationStyle;
}

namespace labelqt::ui {

void initializeAppearance(core::ApplicationStyle style);
QFont withSymbolFont(QFont font);
QFont specialSymbolFont(QFont font, int pixelSize);

} // namespace labelqt::ui
