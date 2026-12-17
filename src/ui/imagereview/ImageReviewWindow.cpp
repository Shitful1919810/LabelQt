#include "ImageReviewWindow.h"
#include "ReviewComparisonBar.h"
#include "ReviewIntakeDialog.h"
#include "ReviewIssuePanel.h"
#include "ReviewPageSidebar.h"
#include "ReviewPairingDialog.h"
#include "services/project/ProjectCreationService.h"
#include "services/project/SessionStateStore.h"
#include "ui/ShortcutUtils.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QFocusEvent>
#ifdef LABELQT_DESKTOP_ARCHIVES
#include "services/transfer/ReviewArchive.h"
#endif
#include "ui/widgets/DialogWindowUtils.h"
#include "ui/widgets/GroupFilterComboBox.h"

#include "core/RuntimePaths.h"
#include "services/transfer/TransferSupport.h"
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QEvent>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include <utility>

using labelqt::services::ImageReviewPair;
using labelqt::services::ImageReviewSession;
using labelqt::services::ReviewOrigin;
using labelqt::services::ReviewSource;

namespace {
QString draftFolder()
{
    const auto root = labelqt::core::userDataDirectory();
    return root.isEmpty() ? QString{} : QDir(root).filePath("image-review");
}

ImageReviewSession::Loader desktopLoader(const ReviewOrigin& origin, bool original)
{
    if (origin.items.isEmpty() || !std::ranges::all_of(origin.items, [](const QString& path) {
            return QFileInfo(path).isAbsolute() && !path.startsWith(':');
        }))
        return {};
    switch (origin.kind) {
    case ReviewOrigin::Directory:
        return
            [dir = origin.key(), original](const auto& stop) { return ReviewSource::directory(dir, stop, original); };
    case ReviewOrigin::Files:
        return [paths = origin.items](const auto& stop) { return ReviewSource::files(paths, stop); };
#ifdef LABELQT_DESKTOP_ARCHIVES
    case ReviewOrigin::Archive:
        return [path = origin.key(), original](const auto& stop) {
            return labelqt::services::ReviewArchive::open(path, stop, original);
        };
#endif
    case ReviewOrigin::Project:
        return [path = origin.key()](const auto& stop) -> ReviewSource::Result {
            return ReviewSource::project(labelqt::services::transfer::readProject(path, {}), 0, stop);
        };
    default:
        return {};
    }
}

ImageReviewSession::Loader snapshot(const labelqt::core::Project& project, int index)
{
    return [project, index](const auto& stop) { return ReviewSource::project(project, index, stop); };
}
} // namespace

ImageReviewWindow::ImageReviewWindow(const labelqt::core::AppPreferences& preferences, QWidget* parent,
                                     const QString& storage)
    : QDialog(parent), m_session(storage.isNull() ? draftFolder() : storage), m_pair(*m_session.pair()),
      m_styles(preferences.groupStyles())
{
    setWindowTitle(tr("Image review"));
    labelqt::ui::configureLargeDialogWindow(*this, {1260, 800}, false);
    // Stylesheet themes apply their palette on polish, before we tint the toolbar icons.
    ensurePolished();
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(0);
    m_sidebar = new ReviewPageSidebar(m_session, this);
    m_issues = new ReviewIssuePanel(m_session, this);
    m_issues->hide();
    setupToolbar(layout);
    layout->addWidget(workspaceui::divider(this, Qt::Horizontal));
    auto* panes = new QHBoxLayout;
    panes->setSpacing(1);
    layout->addLayout(panes, 1);
    panes->addWidget(m_sidebar);
    setupPane(panes, m_a, preferences);
    setupPane(panes, m_b, preferences);
    panes->addWidget(m_issues);
    auto* feedback = m_session.feedback();
    connect(m_b.canvas, &ReviewCanvas::selected, feedback, &labelqt::services::ReviewFeedback::select);
    connect(m_b.canvas, &ReviewCanvas::activated, feedback, &labelqt::services::ReviewFeedback::open);
    connect(feedback, &labelqt::services::ReviewFeedback::changed, this, [this, feedback] {
        m_b.canvas->setAnnotations(feedback->markers(), feedback->marking());
        if (!m_session.hasBoth())
            m_issues->hide();
    });
    layout->addWidget(workspaceui::divider(this, Qt::Horizontal));
    setupNavigation(layout);
    connect(
        m_session.intake(), &labelqt::services::ReviewIntake::ready, this,
        [this] {
            if (isVisible())
                ReviewIntakeDialog::preview(this, *m_session.intake());
            else
                m_session.intake()->discard();
        },
        Qt::QueuedConnection);
    applyShortcuts(preferences);
    // Holding compare hides one canvas and can transfer focus before the release.
    installEventFilter(this);
    connect(qApp, &QApplication::focusChanged, this, [this](QWidget* previous, QWidget* current) {
        if (previous && previous != this && previous->window() == this)
            previous->removeEventFilter(this);
        if (current && current != this && current->window() == this)
            current->installEventFilter(this);
    });
    connect(&m_pair, &ImageReviewPair::comparisonChanged, this, &ImageReviewWindow::updatePanes);
    connect(&m_pair, &ImageReviewPair::linkChanged, this, &ImageReviewWindow::refreshTools);
    connect(&m_pair, &ImageReviewPair::labelsChanged, this, &ImageReviewWindow::refreshLabels);
    connect(&m_pair, &ImageReviewPair::selectionChanged, this, [this] {
        m_a.canvas->setSelectedLabel(m_pair.sourceIndex());
        refreshTools();
    });
    connect(&m_pair, &ImageReviewPair::groupsChanged, this, [this] {
        m_filter->setGroups(m_pair.groups(), m_styles);
        m_a.canvas->setGroups(m_pair.groups());
    });
    connect(&m_session, &ImageReviewSession::currentChanged, this, [this] {
        m_pan.cancel();
        m_comparison->cancelHold();
        updatePanes();
        load(m_a, m_session.page(true));
        load(m_b, m_session.page(false));
    });
    connect(qApp, &QCoreApplication::aboutToQuit, this, [this] {
        if (isVisible() && m_remember)
            m_session.checkpoint();
    });
    setProjectAvailable(false);
    updatePanes();
    refreshLabels();
}

ImageReviewWindow::~ImageReviewWindow()
{
    disconnect(qApp, nullptr, this, nullptr);
    removeEventFilter(this);
    if (auto* focus = QApplication::focusWidget(); focus && focus->window() == this)
        focus->removeEventFilter(this);
    for (auto* child : findChildren<QObject*>())
        disconnect(child, nullptr, this, nullptr);
    // These controls borrow the pair, which is destroyed before QDialog's children.
    delete m_issues;
    delete m_comparison;
    delete m_a.canvas;
    delete m_b.canvas;
}

void ImageReviewWindow::reject()
{
    if (m_session.feedback()->editing()) {
        m_session.feedback()->cancel();
        return;
    }
    QDialog::reject();
}
void ImageReviewWindow::setupToolbar(QVBoxLayout* layout)
{
    auto* tools = new QHBoxLayout;
    tools->setContentsMargins(8, 5, 8, 5);
    tools->setSpacing(5);
    layout->addLayout(tools);
    const auto add = [this, tools](const QString& name, const QString& text, bool caption = false) {
        auto* button = workspaceui::tool(this, name, text, caption);
        tools->addWidget(button);
        return button;
    };
    m_pages = add("list", tr("Pages"), true);
    m_pages->setObjectName("reviewTogglePages");
    m_pages->setCheckable(true);
    m_pages->setChecked(true);
    connect(m_pages, &QToolButton::toggled, m_sidebar, &QWidget::setVisible);
    tools->addWidget(workspaceui::divider(this));
    m_split = add("columns-2", tr("Side by side"), true);
    m_split->setObjectName("reviewSplit");
    m_split->setCheckable(true);
    m_split->setChecked(m_session.sideBySide());
    connect(&m_session, &ImageReviewSession::sideBySideChanged, this,
            [this] { m_split->setChecked(m_session.sideBySide()); });
    connect(m_split, &QToolButton::toggled, &m_session, &ImageReviewSession::setSideBySide);
    connect(m_split, &QToolButton::toggled, this, [this] {
        m_comparison->cancelHold();
        updatePanes();
    });
    m_linked = add("link-2", tr("Link views"), true);
    m_linked->setObjectName("reviewLink");
    m_linked->setToolTip(QCoreApplication::translate("ImageReviewPage", "Sync pan and zoom"));
    m_linked->setCheckable(true);
    connect(m_linked, &QToolButton::clicked, this, [this](bool on) {
        m_pair.setLinkedFrom(on, &primaryPane() == &m_a ? m_pair.original() : m_pair.result());
    });
    m_fit = add("chevrons-left-right", tr("Fit width"), true);
    connect(m_fit, &QToolButton::clicked, this, [this] {
        const auto size = primaryPane().canvas->viewport()->size();
        if (m_split->isChecked())
            m_pair.fitWidth(size);
        else
            m_pair.fitView(&primaryPane() == &m_a ? m_pair.original() : m_pair.result(), size);
    });
    tools->addWidget(workspaceui::divider(this));
    connect(add("minus", tr("Zoom out")), &QToolButton::clicked, this, [this] { changeZoom(0.8); });
    m_zoom = new QLabel(this);
    m_zoom->setObjectName("reviewZoom");
    m_zoom->setMinimumWidth(fontMetrics().horizontalAdvance("800%"));
    m_zoom->setAlignment(Qt::AlignCenter);
    tools->addWidget(m_zoom);
    connect(add("plus", tr("Zoom in")), &QToolButton::clicked, this, [this] { changeZoom(1.25); });
    for (auto* view : {m_pair.original(), m_pair.result()})
        connect(view, &labelqt::services::ReviewViewport::changed, this, &ImageReviewWindow::updateZoom);
    tools->addWidget(workspaceui::divider(this));
    m_showLabels = new QCheckBox(tr("Show labels"), this);
    m_showLabels->setObjectName("reviewShowLabels");
    tools->addWidget(m_showLabels);
    m_filter = new GroupFilterComboBox(this);
    m_filter->setIcon(workspaceui::icon("filter", palette()));
    m_filter->setAutoRaise(true);
    m_filter->setToolButtonStyle(Qt::ToolButtonIconOnly);
    m_filter->setToolTip(QCoreApplication::translate("Main", "Groups"));
    tools->addWidget(m_filter);
    m_previous = add("chevron-left", tr("Previous label"));
    m_counter = new QLabel(this);
    tools->addWidget(m_counter);
    m_next = add("chevron-right", tr("Next label"));
    m_next->setObjectName("reviewNextLabel");
    connect(m_showLabels, &QCheckBox::clicked, &m_pair, &ImageReviewPair::setShowLabels);
    connect(m_filter, &GroupFilterComboBox::selectedGroupsChanged, &m_pair, &ImageReviewPair::setFilter);
    connect(m_previous, &QToolButton::clicked, this,
            [this] { m_pair.locate(m_pair.row() - 1, m_a.canvas->viewport()->size()); });
    connect(m_next, &QToolButton::clicked, this,
            [this] { m_pair.locate(m_pair.row() + 1, m_a.canvas->viewport()->size()); });
    tools->addStretch();
    auto* feedback = m_session.feedback();
    auto* mark = add("square-dashed-mouse-pointer", tr("Mark issue"), true);
    m_markIssue.button = mark;
    mark->setObjectName("reviewMark");
    mark->setCheckable(true);
    auto* issues = add("messages-square", ReviewIssuePanel::tr("Issues (%1)").arg(0), true);
    issues->setObjectName("reviewIssues");
    connect(mark, &QToolButton::clicked, feedback, &labelqt::services::ReviewFeedback::mark);
    connect(issues, &QToolButton::clicked, this, [this, feedback] {
        if (m_issues->isVisible())
            feedback->cancel();
        m_issues->setVisible(!m_issues->isVisible());
    });
    const auto refreshIssues = [this, feedback, mark, issues] {
        mark->setVisible(m_session.hasBoth());
        mark->setEnabled(feedback->canMark() || feedback->marking());
        mark->setChecked(feedback->marking());
        updateMarkCaption();
        issues->setVisible(m_session.hasBoth());
        issues->setText(ReviewIssuePanel::tr("Issues (%1)").arg(feedback->issues().size()));
        issues->setAccessibleName(issues->text());
        issues->setToolTip(issues->text());
    };
    connect(feedback, &labelqt::services::ReviewFeedback::changed, this, refreshIssues);
    refreshIssues();
    auto* options = add("ellipsis", tr("Image review"));
    options->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options);
    options->setMenu(menu);
    auto* undo = menu->addAction(workspaceui::icon("undo-2", palette()), tr("Undo review edit"), &m_session,
                                 &ImageReviewSession::undo);
    auto* redo = menu->addAction(workspaceui::icon("redo-2", palette()), tr("Redo review edit"), &m_session,
                                 &ImageReviewSession::redo);
    menu->addSeparator();
    auto* openRecord = menu->addAction(workspaceui::icon("folder-open", palette()), tr("Open record..."), this,
                                       [this] { chooseRecord(false); });
    auto* history = menu->addAction(workspaceui::icon("history", palette()), ReviewIntakeDialog::tr("Recovery copies"),
                                    this, [this] { ReviewIntakeDialog::history(this, *m_session.intake()); });
    connect(menu, &QMenu::aboutToShow, this, [this, history, openRecord] {
        const bool available = !m_session.feedback()->editing() && !m_session.intake()->pending();
        openRecord->setEnabled(available);
        history->setEnabled(available && !m_session.intake()->copies().isEmpty());
    });
    auto* save = add("save", tr("Save a copy..."));
    connect(save, &QToolButton::clicked, this, [this] { chooseRecord(true); });
    const auto refresh = [this, options, undo, redo, save] {
        const bool available = m_session.hasBoth() && !m_session.loading();
        options->setEnabled(available);
        save->setEnabled(available);
        undo->setEnabled(available && m_session.canUndo());
        redo->setEnabled(available && m_session.canRedo());
    };
    connect(&m_session, &ImageReviewSession::stateChanged, this, refresh);
    refresh();
}

void ImageReviewWindow::setupPane(QHBoxLayout* panes, Pane& pane, const labelqt::core::AppPreferences& preferences)
{
    const bool original = &pane == &m_a;
    pane.panel = new QWidget(this);
    panes->addWidget(pane.panel, 1);
    auto* column = new QVBoxLayout(pane.panel);
    column->setContentsMargins(0, 0, 0, 0);
    column->setSpacing(0);
    auto* header = new QHBoxLayout;
    header->setContentsMargins(6, 2, 8, 2);
    header->setSpacing(10);
    column->addLayout(header);
    auto* choose = workspaceui::tool(pane.panel, "images",
                                     original ? QCoreApplication::translate("ReviewSources", "A  Original")
                                              : QCoreApplication::translate("ReviewSources", "B  Result"),
                                     true);
    choose->setObjectName(original ? "reviewChooseOriginal" : "reviewChooseResult");
    choose->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(choose);
    choose->setMenu(menu);
    header->addWidget(choose);
    const auto add = [this, menu, original](const QString& icon, const QString& text, Input input) {
        menu->addAction(workspaceui::icon(icon, palette()), text, this,
                        [this, original, input] { chooseImage(original, input); });
    };
    add("images", tr("Image files..."), Input::Files);
    add("folder-open", tr("Folder..."), Input::Directory);
#ifdef LABELQT_DESKTOP_ARCHIVES
    add("file-archive", tr("Archive..."), Input::Archive);
#endif
    if (!original) {
        menu->addSeparator();
        auto* revisions = menu->addMenu(ReviewIntakeDialog::tr("Load revisions"));
        const auto addRevision = [this, revisions](const QString& name, Input input) {
            revisions->addAction(name, this, [this, input] { chooseImage(false, input, true); });
        };
        addRevision(tr("Image files..."), Input::Files);
        addRevision(tr("Folder..."), Input::Directory);
#ifdef LABELQT_DESKTOP_ARCHIVES
        addRevision(tr("Archive..."), Input::Archive);
#endif
        connect(menu, &QMenu::aboutToShow, this, [this, revisions] {
            revisions->setEnabled(m_session.hasBoth() && !m_session.loading() && !m_session.feedback()->editing());
        });
    }
    pane.title = new workspaceui::Caption(pane.panel);
    header->addWidget(pane.title, 1);
    if (original) {
        m_projectPage = menu->addAction(workspaceui::icon("file-text", palette()), tr("Current project page"), this,
                                        &ImageReviewWindow::projectPageRequested);
        m_projectPage->setObjectName("reviewProjectPage");
        auto* selector = new QComboBox(pane.panel);
        selector->setObjectName("reviewLabelSource");
        selector->setPlaceholderText(tr("Choose label TXT"));
        selector->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        selector->setMinimumContentsLength(12);
        selector->hide();
        header->addWidget(selector);
        connect(selector, &QComboBox::activated, &m_session, &ImageReviewSession::selectLabelSource);
        connect(&m_session, &ImageReviewSession::labelSourceChanged, this, [this, selector] {
            selector->clear();
            selector->addItems(m_session.labelSources());
            selector->setCurrentIndex(m_session.labelSource());
            selector->setVisible(selector->count() > 1);
            m_a.canvas->setLabels(m_pair.labels());
        });
    }
    pane.canvas = new ReviewCanvas(original ? *m_pair.original() : *m_pair.result(), m_pan, pane.panel);
    pane.canvas->setObjectName(original ? "reviewOriginal" : "reviewResult");
    pane.canvas->setPreferences(preferences);
    column->addWidget(pane.canvas, 1);
    auto* empty = new QPushButton(pane.canvas->viewport());
    empty->setObjectName(original ? "reviewEmptyOriginal" : "reviewEmptyResult");
    empty->setAutoDefault(false);
    auto* overlay = new QVBoxLayout(pane.canvas->viewport());
    overlay->addWidget(empty, 0, Qt::AlignCenter);
    const auto refresh = [this, original, empty, menu] {
        const bool missing = original ? !m_session.hasOriginal() : !m_session.hasResult();
        empty->setVisible(missing);
        if (!missing)
            return;
        const bool unpaired = m_session.hasBoth();
        empty->setEnabled(!m_session.loading());
        empty->setMenu(unpaired ? nullptr : menu);
        empty->setText(unpaired ? tr("Pair pages...") : (original ? tr("A: Original...") : tr("B: Result...")));
        empty->setIcon(workspaceui::icon(unpaired ? "arrow-left-right" : "images", palette()));
    };
    connect(&m_session, &ImageReviewSession::currentChanged, this, refresh);
    connect(&m_session, &ImageReviewSession::stateChanged, this, refresh);
    connect(empty, &QPushButton::clicked, this, [this] {
        if (m_session.hasBoth())
            showReviewPairing(this, m_session);
    });
    refresh();
}

void ImageReviewWindow::setupNavigation(QVBoxLayout* layout)
{
    auto* row = new QHBoxLayout;
    row->setContentsMargins(8, 5, 8, 5);
    row->setSpacing(8);
    layout->addLayout(row);
    auto* previous =
        workspaceui::tool(this, "chevron-left", QCoreApplication::translate("ImageReviewPage", "Previous pair"));
    m_previousPage.button = previous;
    previous->setObjectName("reviewPreviousPage");
    auto* position = new QLabel(this);
    position->setAlignment(Qt::AlignCenter);
    position->setMinimumWidth(fontMetrics().horizontalAdvance("000 / 000"));
    auto* next = workspaceui::tool(this, "chevron-right", QCoreApplication::translate("ImageReviewPage", "Next pair"));
    m_nextPage.button = next;
    next->setObjectName("reviewNextPage");
    auto* summary = new workspaceui::Caption(this);
    m_warning = new QLabel(tr("Different aspect ratios"), this);
    m_comparison = new ReviewComparisonBar(m_pair, this);
    auto* correct = new QPushButton(workspaceui::icon("arrow-left-right", palette()), tr("Pair pages..."), this);
    correct->setObjectName("reviewCorrect");
    correct->setAutoDefault(false);
    correct->setMinimumHeight(32);
    auto* cancel = workspaceui::tool(this, "x", tr("Cancel scan"), true);
    row->addWidget(previous);
    row->addWidget(position);
    row->addWidget(next);
    row->addWidget(workspaceui::divider(this));
    row->addWidget(summary, 1);
    row->addWidget(m_warning);
    row->addWidget(cancel);
    row->addWidget(m_comparison);
    row->addWidget(correct);
    auto* feedback = m_session.feedback();
    auto* pass = new QPushButton(workspaceui::icon("check", palette()), QString{}, this);
    pass->setAutoDefault(false);
    pass->setObjectName("reviewPass");
    pass->setMinimumHeight(32);
    row->addWidget(pass);
    connect(pass, &QPushButton::clicked, feedback, &labelqt::services::ReviewFeedback::togglePass);
    const auto refreshPass = [this, pass, feedback] {
        pass->setVisible(m_session.hasBoth());
        pass->setEnabled(feedback->canPass());
        pass->setText(feedback->passed()           ? tr("Revoke pass")
                      : m_session.nextIndex() >= 0 ? tr("Pass and next")
                                                   : tr("Pass"));
    };
    connect(feedback, &labelqt::services::ReviewFeedback::changed, this, refreshPass);
    refreshPass();
    auto* error = new QLabel(this);
    error->setWordWrap(true);
    error->setTextFormat(Qt::PlainText);
    error->setMargin(6);
    layout->addWidget(error);
    connect(cancel, &QToolButton::clicked, &m_session, &ImageReviewSession::cancel);
    connect(correct, &QPushButton::clicked, this, [this] { showReviewPairing(this, m_session); });
    connect(previous, &QToolButton::clicked, this, [this] { m_session.navigate(m_session.previousIndex()); });
    connect(next, &QToolButton::clicked, this, [this] { m_session.navigate(m_session.nextIndex()); });
    const auto refresh = [this, position, previous, next, error, cancel, correct, summary] {
        position->setText(QStringLiteral("%1 / %2").arg(m_session.index() + 1).arg(m_session.pageCount()));
        previous->setEnabled(m_session.previousIndex() >= 0);
        next->setEnabled(m_session.nextIndex() >= 0);
        summary->setText(m_session.summary());
        summary->setToolTip(m_session.summary());
        error->setText(m_session.error());
        error->setVisible(!m_session.error().isEmpty());
        cancel->setVisible(m_session.loading());
        correct->setEnabled(m_session.hasBoth() && !m_session.loading());
    };
    connect(&m_session, &ImageReviewSession::currentChanged, this, refresh);
    connect(&m_session, &ImageReviewSession::stateChanged, this, refresh);
    refresh();
}

void ImageReviewWindow::updateMarkCaption()
{
    QString caption = tr("Mark issue");
    if (m_session.feedback()->marking())
        caption = tr("Cancel mark");
    else if (!m_session.hasResult())
        caption = QCoreApplication::translate("labelqt::services::ReviewFeedback", "Missing result");
    else if (!m_markIssue.sequence.isEmpty())
        caption += "   " + m_markIssue.sequence.toString(QKeySequence::NativeText);
    m_markIssue.button->setText(caption);
    m_markIssue.button->setAccessibleName(caption);
}

void ImageReviewWindow::applyShortcuts(const labelqt::core::AppPreferences& preferences)
{
    m_comparison->setShortcut(preferences.imageReviewHoldShortcut());
    m_issues->setShortcuts(preferences);
    const auto bind = [](Binding& binding, const QKeySequence& key, const QString& title) {
        binding.sequence = key;
        binding.button->setToolTip(key.isEmpty() ? title : title + " (" + key.toString(QKeySequence::NativeText) + ")");
    };
    bind(m_markIssue, preferences.imageReviewMarkShortcut(), tr("Mark issue"));
    updateMarkCaption();
    bind(m_previousPage, preferences.imageReviewPreviousPageShortcut(),
         QCoreApplication::translate("ImageReviewPage", "Previous pair"));
    bind(m_nextPage, preferences.imageReviewNextPageShortcut(),
         QCoreApplication::translate("ImageReviewPage", "Next pair"));
}

bool ImageReviewWindow::eventFilter(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    if ((watched == this && (type == QEvent::WindowDeactivate || type == QEvent::Hide)) ||
        (type == QEvent::FocusOut && static_cast<QFocusEvent*>(event)->reason() == Qt::PopupFocusReason)) {
        m_pan.cancel();
        m_b.canvas->cancelRegion();
        m_comparison->cancelHold();
        return false;
    }
    if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress && type != QEvent::KeyRelease)
        return false;
    const auto& key = *static_cast<QKeyEvent*>(event);
    const auto* focus = QApplication::focusWidget();
    if (type != QEvent::KeyRelease) {
        if (QApplication::activePopupWidget())
            return false;
        if (m_issues->handleEditorKey(key)) {
            event->accept();
            return true;
        }
        if ((focus && m_issues->isAncestorOf(focus) && m_session.feedback()->editing()) ||
            qobject_cast<const QComboBox*>(focus) || (focus && focus->testAttribute(Qt::WA_InputMethodEnabled)))
            return false;
    }
    if (m_comparison->handleKey(key)) {
        event->accept();
        return true;
    }
    if (type == QEvent::KeyRelease || (m_session.feedback()->editing() && !m_session.feedback()->marking()))
        return false;
    using labelqt::core::AppPreferences;
    const auto combination = AppPreferences::normalizedShortcutKey(labelqt::ui::normalizedShortcutKeyCombination(key));
    for (const auto* binding : {&m_markIssue, &m_previousPage, &m_nextPage}) {
        if (binding->sequence.isEmpty() || AppPreferences::normalizedShortcutKey(binding->sequence[0]) != combination ||
            !binding->button->isVisible())
            continue;
        event->accept();
        if (type == QEvent::KeyPress && !key.isAutoRepeat() && binding->button->isEnabled())
            binding->button->click();
        return true;
    }
    return false;
}

bool ImageReviewWindow::showingOriginal() const
{
    return !m_session.hasResult() || (m_session.hasOriginal() && (m_split->isChecked() || m_pair.originalOnTop()));
}

ImageReviewWindow::Pane& ImageReviewWindow::primaryPane()
{
    return showingOriginal() ? m_a : m_b;
}

void ImageReviewWindow::updatePanes()
{
    const bool split = m_split->isChecked() || !m_session.hasBoth();
    auto& primary = primaryPane();
    if (!split)
        m_pan.transferTo(primary.canvas);
    m_a.panel->setVisible(split || &primary == &m_a);
    m_b.panel->setVisible(split || &primary == &m_b);
    m_comparison->setVisible(!split && m_session.hasOriginal() && m_session.hasResult());
    refreshTools();
}

void ImageReviewWindow::resizeEvent(QResizeEvent* event)
{
    QDialog::resizeEvent(event);
    const bool compact = width() < 900;
    for (auto* button : {m_pages, m_split, m_linked, m_fit})
        if (!button->icon().isNull())
            button->setToolButtonStyle(compact ? Qt::ToolButtonIconOnly : Qt::ToolButtonTextBesideIcon);
}

void ImageReviewWindow::changeZoom(double factor)
{
    for (auto* pane : {&m_a, &m_b}) {
        if (pane->panel->isHidden() || pane->canvas->imageSize().isEmpty())
            continue;
        auto* view = pane == &m_a ? m_pair.original() : m_pair.result();
        view->moveTo(view->center(), view->zoom() * factor);
        if (m_pair.linked())
            break;
    }
}

void ImageReviewWindow::updateZoom()
{
    const auto percent = [](const auto* view) { return QString::number(qRound(100 * view->zoom())) + "%"; };
    if (m_split->isChecked() && m_pair.ready() && !m_pair.linked())
        m_zoom->setText(percent(m_pair.original()) + " / " + percent(m_pair.result()));
    else
        m_zoom->setText(percent(&primaryPane() == &m_a ? m_pair.original() : m_pair.result()));
}

void ImageReviewWindow::chooseRecord(bool save)
{
    const auto filter = tr("Review record (*.labelqt-qc.json)");
    auto path = save ? QFileDialog::getSaveFileName(this, tr("Save a copy..."), {}, filter)
                     : QFileDialog::getOpenFileName(this, tr("Open record..."), {}, filter);
    if (path.isEmpty())
        return;
    if (save) {
        if (!path.endsWith(".labelqt-qc.json", Qt::CaseInsensitive))
            path += ".labelqt-qc.json";
        m_session.exportRecord(path);
    }
    else
        m_session.intake()->open(path);
}

void ImageReviewWindow::chooseImage(bool original, Input input, bool revision)
{
    using namespace labelqt::services;
    const auto submit = [&](ReviewOrigin origin) {
        auto load = desktopLoader(origin, original);
        if (revision)
            m_session.loadRevision(std::move(load), std::move(origin));
        else
            m_session.load(original, std::move(load), std::move(origin));
    };
    const auto scope = original ? FileDialogScope::ReviewOriginal : FileDialogScope::ReviewResult;
    const SessionStateStore store;
    const auto title = original ? tr("A: Original...") : tr("B: Result...");
    const auto folder = store.lastFileDialogDirectory(scope);
    if (input == Input::Directory) {
        const auto dir = QFileDialog::getExistingDirectory(this, title, folder);
        if (!dir.isEmpty()) {
            store.saveLastFileDialogPath(scope, dir);
            submit({ReviewOrigin::Directory, {dir}});
        }
        return;
    }
#ifdef LABELQT_DESKTOP_ARCHIVES
    if (input == Input::Archive) {
        const auto path = QFileDialog::getOpenFileName(
            this, title, folder, tr("Archives (%1)").arg("*.zip *.7z *.rar *.tar *.tar.gz *.tgz *.cbz *.cbr *.cb7"));
        if (!path.isEmpty()) {
            store.saveLastFileDialogPath(scope, path);
            submit({ReviewOrigin::Archive, {path}});
        }
        return;
    }
#endif
    const auto paths = QFileDialog::getOpenFileNames(
        this, title, folder, tr("Images (%1)").arg(ProjectCreationService::supportedImageNameFilters().join(' ')));
    if (!paths.isEmpty()) {
        store.saveLastFileDialogPath(scope, paths.first());
        submit({ReviewOrigin::Files, paths});
    }
}

#ifdef LABELQT_DESKTOP_ARCHIVES
void ImageReviewWindow::openArchive(bool original, const QString& path)
{
    const ReviewOrigin origin{ReviewOrigin::Archive, {path}};
    m_session.load(original, desktopLoader(origin, original), origin);
}
#endif

void ImageReviewWindow::openImages(bool original, const QStringList& paths)
{
    if (!paths.isEmpty()) {
        const ReviewOrigin origin{ReviewOrigin::Files, paths};
        m_session.load(original, desktopLoader(origin, original), origin);
    }
}

void ImageReviewWindow::begin(const labelqt::core::Project& project, int index)
{
    m_remember = true;
    const bool active = index >= 0 && index < project.images().size();
    setProjectAvailable(active);
    const auto context = active ? project.filePath() : QString{};
    const auto resolve = [&](const ReviewOrigin& origin, bool original) {
        if (active && origin.kind == ReviewOrigin::Project && origin.key() == context)
            return snapshot(project, index);
        return desktopLoader(origin, original);
    };
    if ((!active || !context.isEmpty()) && m_session.resume(context, resolve))
        return;
    if (active)
        setProject(project, index);
}

void ImageReviewWindow::hideEvent(QHideEvent* event)
{
    if (m_remember)
        m_session.checkpoint();
    m_session.feedback()->cancel();
    QDialog::hideEvent(event);
}

void ImageReviewWindow::setProjectAvailable(bool available)
{
    m_projectPage->setVisible(available);
}

void ImageReviewWindow::setProject(const labelqt::core::Project& project, int index)
{
    setProjectAvailable(true);
    const auto path = project.filePath();
    m_session.load(true, snapshot(project, index),
                   path.isEmpty() ? ReviewOrigin{} : ReviewOrigin{ReviewOrigin::Project, {path}});
}

void ImageReviewWindow::load(Pane& pane, const labelqt::services::ReviewPage* page)
{
    const auto path = page ? page->path : QString{};
    pane.title->setText(page ? page->name : QStringLiteral("-"));
    const auto source = &pane == &m_a ? m_session.originalTitle() : m_session.resultTitle();
    const auto detail = page && page->storage ? source + "\n" + page->name : path;
    pane.title->setToolTip(detail.isEmpty() ? QString{} : Qt::convertFromPlainText(detail));
    if (page && !page->digest.isEmpty() && pane.loadedPath == path && pane.loadedDigest == page->digest) {
        if (&pane == &m_a)
            pane.canvas->setLabels(m_pair.labels());
        updateSizes();
        return;
    }
    pane.loadedPath.clear();
    pane.loadedDigest.clear();
    const bool readable = page && !page->size.isEmpty();
    pane.canvas->display(readable ? QString{} : path, {}, {});
    updateSizes();
    if (readable)
        pane.canvas->setImageLoading(path, {});
    pane.loader.request(
        page, {2048, 3072},
        [this, &pane, digest = page ? page->digest : QByteArray{}](const QString& name, const QImage& image) {
            if (!image.isNull()) {
                pane.loadedPath = name;
                pane.loadedDigest = digest;
            }
            pane.canvas->display(name, image, &pane == &m_a ? m_pair.labels() : QVector<labelqt::core::Label>{});
            updateSizes();
        });
}

void ImageReviewWindow::updateSizes()
{
    m_pair.setImageSizes(m_a.canvas->imageSize(), m_b.canvas->imageSize(), primaryPane().canvas->viewport()->size());
    refreshTools();
}

void ImageReviewWindow::refreshLabels()
{
    m_a.canvas->setVisibleGroups(m_pair.visibleGroups());
    refreshTools();
}

void ImageReviewWindow::refreshTools()
{
    updateZoom();
    // Temporary comparison must not reflow the toolbar or move the hold target under the pointer.
    const bool project =
        !m_pair.groups().isEmpty() && (m_split->isChecked() || !m_session.hasResult() || m_pair.originalPinned());
    const bool available = project && !m_a.canvas->imageSize().isEmpty();
    m_split->setEnabled(m_session.hasBoth());
    m_linked->setEnabled(m_pair.ready());
    m_linked->setChecked(m_pair.linked());
    m_warning->setVisible(m_pair.ready() && !m_pair.similarAspect());
    m_showLabels->setVisible(project);
    m_showLabels->setEnabled(available);
    m_showLabels->setChecked(m_pair.showLabels());
    for (QWidget* widget : QList<QWidget*>{m_filter, m_previous, m_counter, m_next})
        widget->setVisible(available && m_pair.showLabels());
    m_previous->setEnabled(m_pair.row() > 0);
    m_next->setEnabled(m_pair.row() + 1 < m_pair.count());
    m_counter->setText(QStringLiteral("%1 / %2").arg(m_pair.row() + 1).arg(m_pair.count()));
}
