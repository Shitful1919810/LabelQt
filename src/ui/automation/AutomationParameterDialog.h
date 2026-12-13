#pragma once

#include "core/AppPreferences.h"
#include "services/automation/AutomationService.h"

#include <QJsonObject>
#include <QMap>

#include <optional>

class QWidget;

class AutomationParameterDialog final {
public:
    struct Values {
        QJsonObject parameters;
        QMap<QString, QString> secrets;
        std::optional<labelqt::services::ProjectTaskRequest> request;
    };

    static std::optional<Values> getValues(QWidget* parent, const labelqt::services::AutomationScript& script,
                                           const labelqt::core::Project& project, int current, QVector<int> selected,
                                           const QVector<labelqt::core::LabelGroupStyle>& groupStyles);
};
