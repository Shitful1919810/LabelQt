#include "ui/automation/AutomationScopeWidget.h"

#include "ui/widgets/GroupFilterComboBox.h"
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QLabel>
#include <QSpinBox>

using namespace labelqt::services;

AutomationScopeWidget::AutomationScopeWidget(const AutomationScript& script, const labelqt::core::Project& project,
                                             int current, QVector<int> selected,
                                             const QVector<labelqt::core::LabelGroupStyle>& styles, QWidget* parent)
    : QWidget(parent), m_project(project), m_spec(script.task), m_current(current), m_selected(std::move(selected)),
      m_scope(new QComboBox(this)), m_first(new QSpinBox(this)), m_last(new QSpinBox(this)), m_range(new QWidget(this)),
      m_filter(new GroupFilterComboBox(this)), m_summary(new QLabel(this))
{
    auto* layout = new QFormLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    m_scope->setObjectName("automationScope");
    const auto add = [&](AutomationScope scope, const QString& text) {
        if (script.targets.contains(scope))
            m_scope->addItem(text, static_cast<int>(scope));
    };
    add(AutomationScope::SelectedLabels, tr("Selected labels"));
    add(AutomationScope::CurrentPage, tr("Current page"));
    add(AutomationScope::PageRange, tr("Page range"));
    add(AutomationScope::Project, tr("Entire project"));
    layout->addRow(tr("Target"), m_scope);
    auto* range = new QHBoxLayout(m_range);
    range->setContentsMargins(0, 0, 0, 0);
    for (auto* box : {m_first, m_last}) {
        box->setRange(1, static_cast<int>(project.images().size()));
        box->setValue(current + 1);
        range->addWidget(box, 1);
        connect(box, &QSpinBox::valueChanged, this, &AutomationScopeWidget::updateScope);
        if (box == m_first)
            range->addWidget(new QLabel(tr("to"), m_range));
    }
    layout->addRow(m_range);
    m_filter->setGroups(project.groups(), styles);
    layout->addRow(tr("Groups"), m_filter);
    m_summary->setWordWrap(true);
    m_summary->setTextFormat(Qt::PlainText);
    layout->addRow(m_summary);
    QStringList access;
    if (m_spec.readFields.contains(ProjectField::Text))
        access << tr("Text");
    if (m_spec.readFields.contains(ProjectField::Position))
        access << tr("Position");
    if (m_spec.readFields.contains(ProjectField::Group))
        access << tr("Group");
    if (m_spec.groups || m_spec.readFields.contains(ProjectField::Group))
        access << tr("Group list");
    auto* permissions = new QLabel(tr("Reads: %1").arg(access.isEmpty() ? tr("IDs only") : access.join(", ")), this);
    permissions->setWordWrap(true);
    layout->addRow(permissions);
    QStringList proposals;
    if (m_spec.writeFields.contains(ProjectField::Text))
        proposals << tr("Text");
    if (m_spec.writeFields.contains(ProjectField::Position))
        proposals << tr("Position");
    if (m_spec.writeFields.contains(ProjectField::Group))
        proposals << tr("Group");
    if (m_spec.writeFields.contains(ProjectField::Deleted))
        proposals << tr("Delete labels");
    if (m_spec.allowCreate)
        proposals << tr("Add labels");
    const auto& accessRights = m_spec.structureAccess;
    if (accessRights.contains(StructureAction::OrderLabels))
        proposals << tr("Reorder target labels");
    if (accessRights.contains(StructureAction::CreateGroup))
        proposals << tr("Create groups");
    if (accessRights.contains(StructureAction::RenameGroup))
        proposals << tr("Rename groups project-wide");
    if (accessRights.contains(StructureAction::RemoveGroup))
        proposals << tr("Remove groups project-wide");
    if (accessRights.contains(StructureAction::OrderGroups))
        proposals << tr("Reorder groups project-wide");
    auto* writes =
        new QLabel(proposals.isEmpty() ? tr("Read only") : tr("Proposes: %1").arg(proposals.join(", ")), this);
    writes->setWordWrap(true);
    layout->addRow(writes);
    connect(m_scope, &QComboBox::currentIndexChanged, this, &AutomationScopeWidget::updateScope);
    connect(m_filter, &GroupFilterComboBox::selectedGroupsChanged, this, &AutomationScopeWidget::updateScope);
    updateScope();
}

AutomationScopeWidget::~AutomationScopeWidget()
{
    disconnect(m_scope, nullptr, this, nullptr);
    disconnect(m_filter, nullptr, this, nullptr);
    disconnect(m_first, nullptr, this, nullptr);
    disconnect(m_last, nullptr, this, nullptr);
}

void AutomationScopeWidget::updateScope()
{
    AutomationTargets targets;
    targets.scope = static_cast<AutomationScope>(m_scope->currentData().toInt());
    targets.firstPage = m_first->value() - 1;
    targets.lastPage = m_last->value() - 1;
    m_range->setVisible(targets.scope == AutomationScope::PageRange);
    for (const auto& group : m_filter->selectedGroups())
        targets.groups.insert(m_project.groupId(group));
    m_request.reset();
    const auto request = AutomationScopePlanner::plan(m_spec, m_project, m_current, m_selected, targets);
    int pages = 0, labels = 0;
    if (request) {
        for (const auto& page : m_project.images()) {
            const bool whole = request->pages.contains(page.id);
            if (!whole && request->labels.isEmpty())
                continue;
            const auto previous = labels;
            for (const auto& label : page.labels)
                if ((whole || request->labels.contains(label.id())) &&
                    AutomationScopePlanner::matches(m_project, label, *request))
                    ++labels;
            if (whole || labels != previous)
                ++pages;
        }
        if (labels || request->allowCreate || hasGroupAccess(request->structureAccess))
            m_request = *request;
    }
    m_summary->setText(m_request ? tr("Pages: %1    Labels: %2").arg(pages).arg(labels) : tr("No matching targets"));
    emit validChanged(m_request.has_value());
}
