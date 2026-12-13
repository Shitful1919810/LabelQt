#pragma once

#include "services/automation/AutomationScopePlanner.h"
#include <QJsonObject>

namespace labelqt::services {

struct AutomationDiagnostic {
    QUuid pageId;
    QUuid labelId;
    QString level;
    QString code;
    QString message;
};

struct AutomationTaskResult {
    QUuid taskId;
    QUuid sessionId;
    QVector<LabelChange> changes;
    ProjectStructure structure;
    QVector<AutomationDiagnostic> diagnostics;
    QString summary;
    QString title;
    QString text;
    bool quiet{false};
};

// Wire codec. No live mutation or UI ownership.
namespace AutomationProtocol {
constexpr int version = 2;
std::expected<AutomationTaskSpec, QString> parseTaskSpec(const QJsonObject& object);
QJsonObject input(const ProjectTaskSnapshot& snapshot, const QJsonObject& parameters, QJsonObject selection = {});
constexpr int commandVersion = 3;
std::expected<AutomationTaskResult, QString> result(const QJsonObject& object, int expectedVersion = version);
} // namespace AutomationProtocol
} // namespace labelqt::services
