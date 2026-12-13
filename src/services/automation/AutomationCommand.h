#pragma once

#include "services/automation/AutomationService.h"

class QDir;
namespace labelqt::services::AutomationCommand {
std::expected<QVector<AutomationScript>, QString> parse(const QJsonObject& manifest);
QJsonObject input(const AutomationScript& command, const ProjectTaskSnapshot& snapshot, const QJsonObject& parameters);
std::expected<QStringList, QString> arguments(const QDir& temporary, const AutomationScript& command);
} // namespace labelqt::services::AutomationCommand
