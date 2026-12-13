#pragma once

#include "core/AppPreferences.h"
#include "services/automation/AutomationService.h"
#include <QWidget>

class QComboBox;
class QLabel;
class QSpinBox;
class GroupFilterComboBox;

class AutomationScopeWidget final : public QWidget {
    Q_OBJECT
public:
    AutomationScopeWidget(const labelqt::services::AutomationScript& script, const labelqt::core::Project& project,
                          int current, QVector<int> selected, const QVector<labelqt::core::LabelGroupStyle>& styles,
                          QWidget* parent);
    ~AutomationScopeWidget() override;
    const auto& request() const
    {
        return m_request;
    }

signals:
    void validChanged(bool valid);

private:
    void updateScope();
    const labelqt::core::Project& m_project;
    const labelqt::services::AutomationTaskSpec m_spec;
    const int m_current;
    const QVector<int> m_selected;
    QComboBox* m_scope;
    QSpinBox* m_first;
    QSpinBox* m_last;
    QWidget* m_range;
    GroupFilterComboBox* m_filter;
    QLabel* m_summary;
    std::optional<labelqt::services::ProjectTaskRequest> m_request;
};
