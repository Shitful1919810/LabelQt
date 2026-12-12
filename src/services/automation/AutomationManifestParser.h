#pragma once

#include "services/automation/AutomationService.h"

class QDir;

namespace labelqt::services::AutomationManifestParser {

std::expected<QVector<AutomationScript>, QString> parsePackage(const QDir& directory, bool official,
                                                               int directoryIndex = 0);
QVector<AutomationScript> discover(const QStringList& roots, QStringList* warnings = nullptr);
bool isCurrent(const AutomationScript& script);
QString packageError();

} // namespace labelqt::services::AutomationManifestParser
