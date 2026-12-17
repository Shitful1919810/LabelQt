#pragma once

#include "core/AppPreferences.h"

#include "ui/widgets/CheckableFilterButton.h"

class GroupFilterComboBox final : public CheckableFilterButton {
    Q_OBJECT

public:
    explicit GroupFilterComboBox(QWidget* parent = nullptr);

    void setGroups(const QStringList& groups);
    void setGroups(const QStringList& groups, QVector<labelqt::core::LabelGroupStyle> groupStyles);
    void setGroupStyles(QVector<labelqt::core::LabelGroupStyle> styles);
    QStringList selectedGroups() const;
    void setSelectedGroups(const QStringList& groups);

signals:
    void selectedGroupsChanged(const QStringList& groups);

private:
    QString selectionCountText(int count) const override;
    QVector<labelqt::core::LabelGroupStyle> m_groupStyles;
    QStringList m_groups;
};
