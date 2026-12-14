#pragma once

#include <QStackedWidget>

class QAction;
class QListWidget;
class QMenu;

// Presentation only. All document commands, shortcuts and enablement belong to their original owners.
class WorkspaceShell final : public QStackedWidget {
    Q_OBJECT
public:
    struct Commands {
        QAction *open, *create, *merge, *recover, *save, *undo, *redo;
        QAction *pages, *find, *imageReview, *compare, *preferences;
        QAction *round, *changes, *revision;
        QMenu* scripts;
    };

    WorkspaceShell(QWidget* editor, const Commands& commands, QWidget* parent);
    ~WorkspaceShell() override;
    void showProject(bool opened);
    void setRecentProjects(const QStringList& paths);
signals:
    void editingRequested();
    void openRecent(QString path);
    void reviewToolsToggled(bool visible);

private:
    QWidget* buildHome(const Commands& commands);
    QWidget* buildWorkspace(QWidget* editor, const Commands& commands);
    QListWidget* m_recent;
    QAction* m_review;
};
