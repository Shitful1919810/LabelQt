#pragma once
#include <QIcon>
#include <QLabel>
#include <functional>

class QToolButton;
class QTableView;
class QModelIndex;

namespace workspaceui {

QIcon icon(const QString& name, const QPalette& palette);
QToolButton* tool(QWidget* parent, const QString& name, const QString& text, bool caption = false);

enum class RowActivation { SingleClick, DoubleClick };
void bindRowNavigation(QTableView* table, RowActivation gesture, QObject* receiver,
                       std::function<void(const QModelIndex&)> navigate);

QFrame* divider(QWidget* parent, Qt::Orientation orientation = Qt::Vertical);

class Caption final : public QLabel {
public:
    explicit Caption(QWidget* parent);

protected:
    void paintEvent(QPaintEvent*) override;
};

} // namespace workspaceui
