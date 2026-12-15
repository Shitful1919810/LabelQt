#include "WorkspaceShell.h"
#include "widgets/WorkspaceTools.h"

#include <QAction>
#include <QActionGroup>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QListWidget>
#include <QMenu>
#include <QPointer>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
void decorate(QAction* action, const QString& icon, const QPalette& palette, const QString& caption = {})
{
    action->setIcon(workspaceui::icon(icon, palette));
    if (!caption.isEmpty())
        action->setIconText(caption);
}

QToolBar* commandRow(QWidget* parent)
{
    auto* bar = new QToolBar(parent);
    bar->setMovable(false);
    bar->setIconSize({19, 19});
    bar->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    return bar;
}
} // namespace

WorkspaceShell::WorkspaceShell(QWidget* editor, const Commands& c, QWidget* parent) : QStackedWidget(parent)
{
    decorate(c.open, "folder-open", palette(), tr("Open"));
    decorate(c.create, "file-plus-2", palette());
    decorate(c.merge, "combine", palette());
    decorate(c.recover, "history", palette());
    decorate(c.save, "save", palette());
    decorate(c.undo, "undo-2", palette(), tr("Undo"));
    decorate(c.redo, "redo-2", palette(), tr("Redo"));
    decorate(c.pages, "files", palette(), tr("Pages"));
    decorate(c.find, "search", palette(), tr("Find"));
    decorate(c.compare, "columns-2", palette(), tr("Compare"));
    decorate(c.imageReview, "images", palette());
    decorate(c.preferences, "settings", palette(), tr("Preferences"));
    decorate(c.changes, "list-checks", palette(), tr("Changes"));
    decorate(c.round, "pen-line", palette());
    addWidget(buildHome(c));
    addWidget(buildWorkspace(editor, c));
}

WorkspaceShell::~WorkspaceShell()
{
    disconnect(m_recent, nullptr, this, nullptr);
    disconnect(m_review, nullptr, this, nullptr);
}

QWidget* WorkspaceShell::buildHome(const Commands& c)
{
    auto* home = new QWidget(this);
    auto* outer = new QHBoxLayout(home);
    auto* body = new QWidget(home);
    body->setMaximumSize(880, 500);
    outer->addWidget(body);
    auto* layout = new QVBoxLayout(body);
    layout->setSpacing(18);
    auto* brand = new QLabel(QStringLiteral("LabelQt"), body);
    auto font = brand->font();
    font.setBold(true);
    font.setPointSizeF(font.pointSizeF() * 1.65);
    brand->setFont(font);
    layout->addWidget(brand);
    auto* columns = new QHBoxLayout;
    columns->setSpacing(24);
    layout->addLayout(columns, 1);
    auto* commands = new QVBoxLayout;
    columns->addLayout(commands);
    for (auto* action : {c.open, c.create, c.merge, c.imageReview, c.recover, c.preferences}) {
        auto* button = new QToolButton(body);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        button->setMinimumHeight(40);
        button->setIconSize({21, 21});
        commands->addWidget(button, 0, Qt::AlignLeft);
    }
    commands->addStretch();
    columns->addWidget(workspaceui::divider(body));
    auto* recent = new QVBoxLayout;
    columns->addLayout(recent, 1);
    recent->addWidget(new QLabel(tr("Recent projects"), body));
    m_recent = new QListWidget(body);
    m_recent->setFrameShape(QFrame::NoFrame);
    m_recent->setTextElideMode(Qt::ElideMiddle);
    m_recent->setSpacing(3);
    recent->addWidget(m_recent, 1);
    connect(m_recent, &QListWidget::itemActivated, this,
            [this](QListWidgetItem* item) { emit openRecent(item->data(Qt::UserRole).toString()); });
    return home;
}

void WorkspaceShell::setRecentProjects(const QStringList& paths)
{
    m_recent->clear();
    const auto icon = workspaceui::icon("file-text", palette());
    for (const auto& path : paths) {
        const QFileInfo file(path);
        auto* row = new QListWidgetItem(icon, file.fileName() + '\n' + file.absolutePath(), m_recent);
        if (!file.exists()) {
            row->setIcon(workspaceui::icon("triangle-alert", palette()));
            row->setText(tr("%1 (missing)").arg(row->text()));
        }
        row->setData(Qt::UserRole, path);
        row->setToolTip(path);
    }
    if (paths.isEmpty()) {
        auto* row = new QListWidgetItem(tr("No recent projects"), m_recent);
        row->setFlags(Qt::NoItemFlags);
    }
}

QWidget* WorkspaceShell::buildWorkspace(QWidget* editor, const Commands& c)
{
    auto* workspace = new QWidget(this);
    auto* layout = new QVBoxLayout(workspace);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    auto* row = new QHBoxLayout;
    row->setContentsMargins(6, 4, 6, 4);
    auto* primary = commandRow(workspace);
    if (!c.open->icon().isNull())
        primary->setToolButtonStyle(Qt::ToolButtonIconOnly);
    primary->addActions({c.open, c.save});
    primary->addSeparator();
    primary->addActions({c.undo, c.redo});
    row->addWidget(primary);
    auto* navigation = commandRow(workspace);
    navigation->addSeparator();
    navigation->addActions({c.pages, c.find});
    row->addWidget(navigation);
    row->addStretch();
    auto* modes = commandRow(workspace);
    modes->setToolButtonStyle(Qt::ToolButtonTextOnly);
    auto* modeGroup = new QActionGroup(modes);
    auto* edit = modes->addAction(tr("Edit"));
    connect(modeGroup, &QActionGroup::triggered, this, &WorkspaceShell::editingRequested);
    m_review = modes->addAction(tr("Proofreading"));
    m_review->setObjectName("reviewWorkspace");
    edit->setObjectName("editWorkspace");
    for (auto* mode : {edit, m_review}) {
        mode->setCheckable(true);
        modeGroup->addAction(mode);
    }
    edit->setChecked(true);
    modes->addAction(c.imageReview);
    row->addWidget(modes);
    row->addStretch();
    auto* tools = commandRow(workspace);
    tools->addAction(c.compare);
    row->addWidget(tools);
    auto* scripts = workspaceui::tool(workspace, "blocks", tr("Scripts"), true);
    scripts->setObjectName("workspaceScripts");
    // A menu bar and a tool button need separate popup windows, but share the live commands.
    auto* popup = new QMenu(scripts);
    connect(popup, &QMenu::aboutToShow, popup, [popup, source = QPointer<QMenu>(c.scripts)] {
        popup->clear();
        if (source)
            popup->addActions(source->actions());
    });
    scripts->setMenu(popup);
    scripts->setPopupMode(QToolButton::InstantPopup);
    row->addWidget(scripts);
    auto* prefs = workspaceui::tool(workspace, "settings", c.preferences->iconText());
    prefs->setObjectName("preferencesButton");
    prefs->setDefaultAction(c.preferences);
    row->addWidget(prefs);
    layout->addLayout(row);
    auto* secondary = commandRow(workspace);
    secondary->addActions({c.round, c.changes, c.revision});
    secondary->hide();
    layout->addWidget(secondary);
    layout->addWidget(workspaceui::divider(workspace, Qt::Horizontal));
    layout->addWidget(editor, 1);
    connect(m_review, &QAction::toggled, this, &WorkspaceShell::reviewToolsToggled);
    connect(m_review, &QAction::toggled, secondary, &QWidget::setVisible);
    return workspace;
}

void WorkspaceShell::showProject(bool opened)
{
    setCurrentIndex(opened ? 1 : 0);
}
