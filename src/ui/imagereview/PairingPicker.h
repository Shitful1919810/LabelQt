#pragma once
#include "PairingTable.h"
namespace pairingui {
int choosePage(QWidget* parent, Draft& draft, int index, bool sequence);
bool replacePage(QWidget* parent, Draft& draft, int a, int b);
} // namespace pairingui
