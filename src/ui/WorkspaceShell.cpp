#include "WorkspaceShell.h"
#include "widgets/WorkspaceTools.h"

#include <oclero/qlementine/widgets/SegmentedControl.hpp>
#include <QPushButton>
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
    bar->setIconSize({22, 22});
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
    body->setMaximumSize(1100, 660);
    outer->setContentsMargins(36, 40, 36, 24);
    outer->addWidget(body);
    auto* layout = new QVBoxLayout(body);
    layout->setSpacing(14);
    auto* header = new QHBoxLayout;
    auto* title = new QLabel(tr("Recent projects"), body);
    auto font = title->font();
    font.setWeight(QFont::DemiBold);
    font.setPointSizeF(font.pointSizeF() * 1.35);
    title->setFont(font);
    header->addWidget(title, 1);
    auto addCommand = [body](QHBoxLayout* row, QAction* action) {
        auto* button = new QToolButton(body);
        button->setDefaultAction(action);
        button->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        button->setAutoRaise(true);
        row->addWidget(button);
    };
    addCommand(header, c.create);
    addCommand(header, c.open);
    layout->addLayout(header);
    m_recent = new QListWidget(body);
    m_recent->setFrameShape(QFrame::NoFrame);
    m_recent->setTextElideMode(Qt::ElideMiddle);
    m_recent->setSpacing(1);
    m_recent->setAlternatingRowColors(true);
    layout->addWidget(m_recent, 1);
    auto* footer = new QHBoxLayout;
    for (auto* action : {c.merge, c.imageReview, c.recover, c.preferences})
        addCommand(footer, action);
    footer->addStretch();
    auto* resume = new QPushButton(workspaceui::icon("arrow-right", palette()), tr("Continue editing"), body);
    resume->setDefault(true);
    resume->setObjectName("resumeProject");
    footer->addWidget(resume);
    layout->addLayout(footer);
    connect(m_recent, &QListWidget::currentItemChanged, resume, [resume](QListWidgetItem* item) {
        resume->setEnabled(item && item->data(Qt::UserRole).isValid());
    });
    resume->setEnabled(false);
    connect(resume, &QPushButton::clicked, this, [this] {
        if (auto* item = m_recent->currentItem())
            emit openRecent(item->data(Qt::UserRole).toString());
    });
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
        row->setSizeHint({0, m_recent->fontMetrics().height() * 2 + 14});
    }
    if (!paths.isEmpty())
        m_recent->setCurrentRow(0);
    else {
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
    row->setContentsMargins(10, 5, 10, 5);
    row->setSpacing(5);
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
    using oclero::qlementine::SegmentedControl;
    auto* modes = new SegmentedControl(workspace);
    modes->setObjectName("workspaceModes");
    auto* modeGroup = new QActionGroup(modes);
    auto* edit = modeGroup->addAction(tr("Translate"));
    m_review = modeGroup->addAction(tr("Proofreading"));
    m_review->setObjectName("reviewWorkspace");
    edit->setObjectName("editWorkspace");
    edit->setCheckable(true);
    m_review->setCheckable(true);
    edit->setChecked(true);
    modes->addItem(edit->text(), workspaceui::icon("pen-line", palette()));
    modes->addItem(m_review->text(), workspaceui::icon("list-checks", palette()));
    modes->setCurrentIndex(0);
    connect(modeGroup, &QActionGroup::triggered, this, &WorkspaceShell::editingRequested);
    connect(modes, &SegmentedControl::currentIndexChanged, this, [modes, edit, review = m_review] {
        auto* action = modes->currentIndex() == 0 ? edit : review;
        if (!action->isChecked())
            action->trigger();
    });
    connect(modeGroup, &QActionGroup::triggered, modes, [modes, edit](QAction* selected) {
        modes->setCurrentIndex(selected == edit ? 0 : 1);
    });
    row->addWidget(modes);
    // Image review owns a separate session and does not change the editor mode.
    auto* images = workspaceui::tool(workspace, "images", c.imageReview->iconText(), true);
    images->setDefaultAction(c.imageReview);
    row->addWidget(images);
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
    auto* header = new QWidget(workspace);
    header->setAutoFillBackground(true);
    header->setBackgroundRole(QPalette::Base);
    header->setLayout(row);
    layout->addWidget(header);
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
