#include "ui/widgets/GroupFilterComboBox.h"

#include "ui/widgets/WorkspaceTools.h"

#include <utility>

GroupFilterComboBox::GroupFilterComboBox(QWidget* parent) : CheckableFilterButton(parent)
{
    setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    setTexts(tr("All groups"), tr("No groups"), {});
    connect(this, &CheckableFilterButton::selectionChanged, this,
            [this] { emit selectedGroupsChanged(selectedGroups()); });
}

void GroupFilterComboBox::setGroups(const QStringList& groups, QVector<labelqt::core::LabelGroupStyle> styles)
{
    m_groupStyles = std::move(styles);
    setGroups(groups);
}

void GroupFilterComboBox::setGroups(const QStringList& groups)
{
    m_groups = groups;
    QVector<CheckableFilterOption> options;
    options.reserve(groups.size());
    for (qsizetype i = 0; i < groups.size(); ++i) {
        const auto& group = groups.at(i);
        QIcon icon;
        if (i < m_groupStyles.size()) {
            const auto& style = m_groupStyles.at(i);
            icon = workspaceui::markerIcon(style.markerShape, style.groupColor);
        }
        options.append({group, group, icon});
    }
    setOptions(std::move(options));
}

void GroupFilterComboBox::setGroupStyles(QVector<labelqt::core::LabelGroupStyle> styles)
{
    const QSignalBlocker blocker(this);
    const auto selected = selectedKeys();
    setGroups(m_groups, std::move(styles));
    setSelectedKeys(selected);
}

QStringList GroupFilterComboBox::selectedGroups() const
{
    return selectedTexts();
}

void GroupFilterComboBox::setSelectedGroups(const QStringList& groups)
{
    QSet<QString> keys(groups.cbegin(), groups.cend());
    keys.intersect(QSet<QString>(m_groups.cbegin(), m_groups.cend()));
    setSelectedKeys(std::move(keys));
}

QString GroupFilterComboBox::selectionCountText(int count) const
{
    return tr("%n group(s)", nullptr, count);
}
