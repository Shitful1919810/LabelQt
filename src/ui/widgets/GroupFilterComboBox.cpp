#include "ui/widgets/GroupFilterComboBox.h"

#include "ui/widgets/WorkspaceTools.h"
#include <oclero/qlementine/style/QlementineStyle.hpp>
#include <QCheckBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QSignalBlocker>
#include <QToolButton>
#include <QWidgetAction>

#include <utility>

GroupFilterComboBox::GroupFilterComboBox(QWidget* parent) : QToolButton(parent), m_menu(this)
{
    setPopupMode(QToolButton::InstantPopup);
    setMenu(&m_menu);
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    updateButtonText();
}

void GroupFilterComboBox::setGroups(const QStringList& groups, QVector<labelqt::core::LabelGroupStyle> groupStyles)
{
    m_groupStyles = std::move(groupStyles);
    setGroups(groups);
}

void GroupFilterComboBox::setGroups(const QStringList& groups)
{
    m_groups = groups;
    m_selectedGroups.clear();
    for (const QString& group : m_groups) {
        m_selectedGroups.insert(group);
    }
    rebuildMenu();
    updateButtonText();
}

void GroupFilterComboBox::setGroupStyles(QVector<labelqt::core::LabelGroupStyle> styles)
{
    m_groupStyles = std::move(styles);
    rebuildMenu();
}

void GroupFilterComboBox::setSelectedGroups(const QStringList& groups)
{
    QSet<QString> selected;
    for (const auto& group : groups)
        if (m_groups.contains(group))
            selected.insert(group);
    if (selected == m_selectedGroups)
        return;
    m_selectedGroups = std::move(selected);
    refreshMenuChecks();
    emitSelectionChanged();
}

QStringList GroupFilterComboBox::selectedGroups() const
{
    QStringList groups;
    for (const QString& group : m_groups) {
        if (m_selectedGroups.contains(group)) {
            groups.append(group);
        }
    }
    return groups;
}

bool GroupFilterComboBox::isAllSelected() const
{
    return m_selectedGroups.size() == m_groups.size();
}

void GroupFilterComboBox::rebuildMenu()
{
    m_menu.clear();

    auto* actionsWidgetAction = new QWidgetAction(&m_menu);
    auto* actionsWidget = new QWidget(&m_menu);
    auto* actionsLayout = new QHBoxLayout(actionsWidget);
    actionsLayout->setContentsMargins(8, 2, 8, 2);
    actionsLayout->setSpacing(4);
    auto* selectAllButton = new QToolButton(actionsWidget);
    selectAllButton->setText(tr("Select All"));
    selectAllButton->setAutoRaise(true);
    selectAllButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto* separator = new QFrame(actionsWidget);
    separator->setFrameShape(QFrame::VLine);
    separator->setFrameShadow(QFrame::Sunken);
    auto* clearButton = new QToolButton(actionsWidget);
    clearButton->setText(tr("Clear"));
    clearButton->setAutoRaise(true);
    clearButton->setToolButtonStyle(Qt::ToolButtonTextOnly);
    actionsLayout->addWidget(selectAllButton);
    actionsLayout->addWidget(separator);
    actionsLayout->addWidget(clearButton);
    actionsLayout->addStretch();
    actionsWidgetAction->setDefaultWidget(actionsWidget);
    m_menu.addAction(actionsWidgetAction);
    connect(selectAllButton, &QToolButton::clicked, this, &GroupFilterComboBox::selectAll);
    connect(clearButton, &QToolButton::clicked, this, &GroupFilterComboBox::clearSelection);

    m_menu.addSeparator();

    for (qsizetype index = 0; index < m_groups.size(); ++index) {
        const auto& group = m_groups.at(index);
        auto* action = new QWidgetAction(&m_menu);
        auto* checkBox = new QCheckBox(group, &m_menu);
        if (index < m_groupStyles.size()) {
            const auto& style = m_groupStyles.at(index);
            // The parent tool button recolors its icons, but group colors carry meaning.
            oclero::qlementine::QlementineStyle::setAutoIconColor(checkBox, oclero::qlementine::AutoIconColor::None);
            checkBox->setIcon(workspaceui::markerIcon(style.markerShape, style.groupColor));
            checkBox->setIconSize({16, 16});
        }
        checkBox->setProperty("filterKey", group);
        checkBox->setChecked(m_selectedGroups.contains(group));
        action->setDefaultWidget(checkBox);
        m_menu.addAction(action);

        connect(checkBox, &QCheckBox::toggled, this, [this, group](bool checked) {
            if (checked) {
                m_selectedGroups.insert(group);
            }
            else {
                m_selectedGroups.remove(group);
            }
            updateButtonText();
            emitSelectionChanged();
        });
    }
}

void GroupFilterComboBox::refreshMenuChecks()
{
    for (QAction* action : m_menu.actions()) {
        auto* widgetAction = qobject_cast<QWidgetAction*>(action);
        if (widgetAction == nullptr) {
            continue;
        }
        auto* checkBox = qobject_cast<QCheckBox*>(widgetAction->defaultWidget());
        if (checkBox == nullptr) {
            continue;
        }
        const QString group = checkBox->property("filterKey").toString();
        const QSignalBlocker blocker(checkBox);
        checkBox->setChecked(m_selectedGroups.contains(group));
    }
}

void GroupFilterComboBox::selectAll()
{
    for (const QString& group : m_groups) {
        m_selectedGroups.insert(group);
    }
    refreshMenuChecks();
    updateButtonText();
    emitSelectionChanged();
}

void GroupFilterComboBox::clearSelection()
{
    m_selectedGroups.clear();
    refreshMenuChecks();
    updateButtonText();
    emitSelectionChanged();
}

void GroupFilterComboBox::emitSelectionChanged()
{
    emit selectedGroupsChanged(selectedGroups());
}

void GroupFilterComboBox::updateButtonText()
{
    if (m_groups.isEmpty() || m_selectedGroups.isEmpty()) {
        setText(tr("No groups"));
    }
    else if (isAllSelected()) {
        setText(tr("All groups"));
    }
    else if (m_selectedGroups.size() == 1) {
        setText(selectedGroups().first());
    }
    else {
        setText(tr("%n group(s)", nullptr, static_cast<int>(m_selectedGroups.size())));
    }
}
