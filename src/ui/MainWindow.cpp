#include "ui/MainWindow.h"
#include "ui/WorkspaceShell.h"
#include "ui/widgets/SpecialSymbolController.h"
#include "ui/widgets/ThemeManager.h"
#include "ui/widgets/WorkspaceTools.h"

#include "core/LabelPlusDocument.h"
#include "services/automation/ProjectTaskService.h"
#include "services/label/LabelClipboardService.h"
#include "services/label/LabelNavigator.h"
#include "services/label/LabelPastePlanner.h"
#include "services/project/ProjectCreationService.h"
#include "services/project/ProjectImageValidator.h"
#include "services/project/SaveChangesDecision.h"
#include "services/project/SessionStateStore.h"
#include "services/proofread/TextDiffService.h"
#include "ui/EditorStateController.h"
#include "ui/MainWindowShortcutController.h"
#include "ui/automation/AutomationController.h"
#include "ui/automation/AutomationShortcutController.h"
#include "ui/canvas/CanvasBottomBar.h"
#include "ui/canvas/CanvasLabelTextEditController.h"
#include "ui/canvas/ImagePageViewController.h"
#include "ui/imagereview/ImageReviewWindow.h"
#include "ui/labeltable/LabelEditDelegates.h"
#include "ui/labeltable/LabelSelectionController.h"
#include "ui/labeltable/LabelTableView.h"
#include "ui/labeltable/ViewportFittedTableColumns.h"
#include "ui/preferences/PreferenceDialog.h"
#include "ui/project/PageOrderDialog.h"
#include "ui/project/PageSelectorComboBox.h"
#include "ui/project/ProjectExternalChangeController.h"
#include "ui/project/ProjectMergeDialog.h"
#include "ui/project/ProjectRecoveryController.h"
#include "ui/project/ProjectViewController.h"
#include "ui/proofread/ProofreadingController.h"
#include "ui/search/ProjectSearchPanel.h"
#include "ui/widgets/DialogWindowUtils.h"
#include "ui/widgets/LicenseDialog.h"

#include <QAbstractItemDelegate>
#include <QAbstractItemView>
#include <QAction>
#include <QApplication>
#include <QClipboard>
#include <QCloseEvent>
#include <QComboBox>
#include <QDialog>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QInputDialog>
#include <QItemSelectionModel>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QMenuBar>
#include <QMessageBox>
#include <QPixmap>
#include <QPalette>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSet>
#include <QSignalBlocker>
#include <QSlider>
#include <QSplitter>
#include <QStackedLayout>
#include <QStatusBar>
#include <QStringList>
#include <QStringView>
#include <QTableView>
#include <QTextCursor>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <expected>
#include <optional>
#include <stdexcept>
#include <utility>

namespace {
constexpr int defaultLabelNumberColumnWidth = 72;
constexpr int defaultLabelTextColumnWidth = 560;
constexpr int defaultLabelGroupColumnWidth = 120;
constexpr int minimumLabelNumberColumnWidth = 40;
constexpr int minimumLabelTextColumnWidth = 120;
constexpr int minimumLabelGroupColumnWidth = 60;

QMessageBox::StandardButton showMainWindowMessageBox(QWidget* parent, QMessageBox::Icon icon, const QString& title,
                                                     const QString& text,
                                                     QMessageBox::StandardButtons buttons = QMessageBox::Ok,
                                                     QMessageBox::StandardButton defaultButton = QMessageBox::NoButton)
{
    QMessageBox messageBox(parent);
    messageBox.setWindowTitle(title);
    messageBox.setText(text);
    messageBox.setIcon(icon);
    messageBox.setStandardButtons(buttons);
    if (defaultButton != QMessageBox::NoButton) {
        messageBox.setDefaultButton(defaultButton);
    }
    messageBox.setAttribute(Qt::WA_DeleteOnClose, false);
    return static_cast<QMessageBox::StandardButton>(messageBox.exec());
}

void showMainWindowInformation(QWidget* parent, const QString& title, const QString& text)
{
    showMainWindowMessageBox(parent, QMessageBox::Information, title, text);
}

void showMainWindowWarning(QWidget* parent, const QString& title, const QString& text)
{
    showMainWindowMessageBox(parent, QMessageBox::Warning, title, text);
}

void showMainWindowCritical(QWidget* parent, const QString& title, const QString& text)
{
    showMainWindowMessageBox(parent, QMessageBox::Critical, title, text);
}

} // namespace

MainWindow::MainWindow(QWidget* parent)
    : QMainWindow(parent), m_labelModel(new LabelTableModel(this)), m_labelTextDelegate(new LabelTextDelegate(this)),
      m_labelGroupDelegate(new LabelGroupDelegate(this))
{
    const labelqt::core::AppPreferencesLoadResult preferences = labelqt::core::AppPreferences::loadWithDiagnostics();
    m_preferences = preferences.preferences;
    m_preferenceWarnings = preferences.warnings;
    qApp->installEventFilter(this);
    m_shortcutController = new MainWindowShortcutController(this, this);
    m_shortcutController->setPreferences(m_preferences);
    m_shortcutController->setCallbacks({
        [this]() { selectAdjacentVisibleLabelFromShortcut(true); },
        [this]() { selectAdjacentVisibleLabelFromShortcut(false); },
        [this]() {
            commitActiveTextInput();
            selectPreviousPage();
        },
        [this]() {
            commitActiveTextInput();
            selectNextPage();
        },
        [this]() { editCurrentLabelText(); },
        [this]() { copyToClipboard(); },
        [this]() { cutSelectedLabelsToClipboard(); },
        [this]() { pasteLabelsFromClipboard(); },
        [this]() { deleteSelectedLabels(); },
    });
    m_automationController = new AutomationController(this, this);
    m_automationController->setPreferences(m_preferences);
    m_automationController->setCallbacks({
        [this]() { return project().isEmpty(); },
        [this]() {
            commitActiveTextInput();
            commitCanvasLabelTextEditor();
            commitPendingTextEdit();
        },
        [this]() -> const labelqt::core::Project& { return project(); },
        [this](int image, int label) { revealLabel(image, label); },
        [this]() { return m_preferences.groupStyles(); },
        [this]() { return m_currentImageIndex; },
        [this]() -> std::optional<QRectF> {
            if (m_canvas != nullptr && m_canvas->hasSelection())
                return m_canvas->normalizedSelectionRect();
            return std::nullopt;
        },
        [this]() { return selectedLabelIndexes(); },
    });
    m_automationShortcutController = new AutomationShortcutController(this, this);
    m_automationShortcutController->setPreferences(m_preferences);
    connect(m_automationController, &AutomationController::scriptsChanged, m_automationShortcutController,
            &AutomationShortcutController::setScripts);
    connect(m_automationController, &AutomationController::discoveryWarningsFound, this,
            &MainWindow::showAutomationDiscoveryWarnings);
    connect(m_automationController, &AutomationController::editingBlockedChanged, this,
            &MainWindow::setAutomationEditingBlocked);
    connect(m_automationController, &AutomationController::statusMessageRequested, this,
            [this](const QString& message, int timeoutMs) {
                if (timeoutMs > 0) {
                    statusBar()->showMessage(message, timeoutMs);
                }
                else {
                    statusBar()->showMessage(message);
                }
            });
    connect(m_automationShortcutController, &AutomationShortcutController::scriptTriggered, this,
            [this](const QString& scriptId) {
                if (m_automationController != nullptr) {
                    m_automationController->runScriptById(scriptId);
                }
            });
    connect(m_automationShortcutController, &AutomationShortcutController::missingScriptTriggered, this,
            [this](const QString& scriptId) {
                if (m_automationController != nullptr) {
                    m_automationController->showMissingScriptMessage(scriptId);
                }
            });
    m_projectViewController = new ProjectViewController(this);
    m_imagePageViewController = new ImagePageViewController(this);
    m_imagePageViewController->setCache(&m_imagePageCache);
    m_imagePageViewController->setProjectProvider([this]() -> const labelqt::core::Project& { return project(); });
    m_imagePageViewController->setCurrentImageIndexProvider([this]() { return m_currentImageIndex; });
    m_imagePageViewController->setPreviewTargetSizeProvider([this]() { return imagePreviewTargetSize(); });
    m_canvasTextEditController = new CanvasLabelTextEditController(this);
    m_canvasTextEditController->setPreferences(m_preferences);
    m_editorStateController = new EditorStateController(this);
    m_editorStateController->setCallbacks([this]() { commitCanvasLabelTextEditor(); },
                                          [this]() { commitPendingTextEdit(); }, [this]() { editCurrentLabelText(); },
                                          [this]() { openCanvasLabelTextEditorForCurrentLabel(); });
    connect(m_canvasTextEditController, &CanvasLabelTextEditController::previewTextChanged, this,
            [this](int labelIndex, const QString& text) {
                if (m_canvas != nullptr) {
                    m_canvas->setLabelTextPreview(labelIndex, text);
                }
            });
    connect(m_canvasTextEditController, &CanvasLabelTextEditController::closed, this, [this](int labelIndex) {
        if (m_canvas != nullptr) {
            m_canvas->clearLabelTextPreview(labelIndex);
            m_canvas->setSelectedLabelTextBubblesVisible(true);
        }
    });
    connect(m_canvasTextEditController, &CanvasLabelTextEditController::textCommitted, this,
            [this](int imageIndex, int labelIndex, const QString& text) {
                if (m_labelEditController == nullptr || imageIndex < 0 || imageIndex >= project().images().size()) {
                    return;
                }
                const labelqt::core::ImageEntry& image = project().images().at(imageIndex);
                if (labelIndex < 0 || labelIndex >= image.labels.size() || image.labels.at(labelIndex).text() == text) {
                    return;
                }

                m_labelEditController->setLabelText(imageIndex, labelIndex, text);
                if (imageIndex == m_currentImageIndex) {
                    refreshCurrentLabelUi();
                    if (labelIndex == m_currentLabelIndex) {
                        selectLabel(labelIndex);
                    }
                }
            });
    m_labelTableMaxTextRows = m_preferences.labelTableMaxTextRows();
    m_labelTextDelegate->setCommitShortcut(m_preferences.commitLabelTextShortcut());
    m_labelTextDelegate->setMaximumTextRows(m_labelTableMaxTextRows);
    m_undoStack.setChangedCallback([this]() { updateUndoRedoActions(); });
    m_projectWorkflowController = std::make_unique<labelqt::services::ProjectWorkflowController>(
        m_projectController, m_undoStack, tr("Reorder pages"));
    m_projectWorkflowController->setCallbacks(
        [this](QVector<labelqt::core::ImageEntry> images, const QString& preferredImageName, int fallbackImageIndex,
               int zoomPercent, QPointF normalizedCenter, std::optional<QStringList> commentLines) {
            replaceProjectImages(std::move(images), preferredImageName, fallbackImageIndex, zoomPercent,
                                 normalizedCenter, std::move(commentLines));
        },
        [this]() { markDirty(); });
    m_labelEditController =
        std::make_unique<labelqt::services::LabelEditController>(m_projectController, m_undoStack,
                                                                 labelqt::services::LabelEditCommandTexts{
                                                                     tr("Add label"),
                                                                     tr("Edit label text"),
                                                                     tr("Change label group"),
                                                                     tr("Move label"),
                                                                     tr("Delete labels"),
                                                                     tr("Reorder labels"),
                                                                     tr("Paste labels"),
                                                                     tr("Add group"),
                                                                     tr("Remove group"),
                                                                     tr("Add %1 %2 label %3"),
                                                                     tr("Delete %1 %2 label %3"),
                                                                     tr("Edit %1 %2 label %3"),
                                                                     tr("Change %1 %2 label %3"),
                                                                     tr("Move %1 %2 label %3"),
                                                                     tr("Reorder labels on %1"),
                                                                     tr("Paste %2 label(s) on %1"),
                                                                     tr("Add group %1"),
                                                                     tr("Remove group %1"),
                                                                 });
    m_labelEditController->setCallbacks(
        [this](int imageIndex, int labelIndex) { refreshLabelEditSelection(imageIndex, labelIndex); },
        [this](int imageIndex, QVector<int> labelIndexes) {
            refreshLabelEditSelection(imageIndex, std::move(labelIndexes));
        },
        [this](int imageIndex) { clearLabelEditSelection(imageIndex); },
        [this](const auto& previous) { refreshBatch(previous); },
        [this]() { markDirty(); });
    m_labelSelectionController = std::make_unique<LabelSelectionController>();
    m_automationController->setTaskService(
        new labelqt::services::ProjectTaskService(m_projectController, *m_labelEditController, m_automationController));
    connect(&m_projectController, &labelqt::services::ProjectController::storageChanged, m_automationController,
            &AutomationController::invalidateOldReview);

    setWindowTitle(QStringLiteral("LabelQt"));
    resize(1200, 800);

    createActions();
    m_recoveryController = new ProjectRecoveryController(
        this, m_projectController,
        {[this]() -> const labelqt::core::AppPreferences& { return m_preferences; },
         [this] { return isProjectEditingBlocked(); },
         [this] {
             commitActiveTextInput();
             return promptToSaveIfDirty();
         },
         [this] { detachProjectViewsFromProjectData(); },
         [this](bool replaced) {
             if (replaced)
                 m_undoStack.clear();
             refreshProjectUi();
         },
         [this] { return saveProjectAs(); },
         [this](const QString& path, std::optional<labelqt::services::FileRevision> revision) {
             saveProjectSessionState();
             return loadProjectFile(path, true, tr("Loaded %1").arg(path), revision);
         },
         [this] { commitActiveTextInput(); }},
        this);
    createMenus();
    createCentralWidget();
    applyLabelTableFont();
    applyTextEditorFont();
    setEditorEnabled(false);
    m_operationMessageLabel = new QLabel(this);
    m_operationMessageLabel->setTextFormat(Qt::RichText);
    m_operationMessageLabel->setVisible(false);
    statusBar()->addWidget(m_operationMessageLabel, 1);
    m_warningLabel = new QLabel(this);
    m_warningLabel->setTextFormat(Qt::PlainText);
    m_warningLabel->setStyleSheet(QStringLiteral("QLabel { color: #b26a00; font-weight: 600; }"));
    m_warningLabel->setVisible(false);
    statusBar()->addPermanentWidget(m_warningLabel);
    m_proofreadingStatusLabel = new QLabel(tr("Revision mode"), this);
    m_proofreadingStatusLabel->setStyleSheet(QStringLiteral(
        "QLabel { color: #7c2d12; background: #fed7aa; border: 1px solid #fb923c; padding: 2px 6px; "
        "font-weight: 700; }"));
    m_proofreadingStatusLabel->setToolTip(tr("Proofreading baseline is active."));
    m_proofreadingStatusLabel->setVisible(false);
    statusBar()->addPermanentWidget(m_proofreadingStatusLabel);
    m_proofreadingController = new ProofreadingController(
        this, m_projectController, m_undoStack,
        {
            [this]() -> labelqt::core::Project& { return project(); },
            [this]() -> const labelqt::core::AppPreferences& { return m_preferences; },
            [this]() { commitActiveTextInput(); },
            [this]() { return isProjectEditingBlocked(); },
            [this]() { markDirty(); },
            [this](int imageIndex, int labelIndex) {
                if (labelIndex >= 0) selectLabelAndCenter(imageIndex, labelIndex);
                else selectImage(imageIndex);
            },
            [this](const QString& message, int timeoutMs) { statusBar()->showMessage(message, timeoutMs); },
            [this] { return qMakePair(m_currentImageIndex, m_currentLabelIndex); },
        },
        this);
    m_proofreadingController->setUi(m_startProofreadingAction, m_showProofreadingChangesAction,
                                    m_compareWithProjectAction, m_proofreadingStatusLabel, m_proofreadingMenu,
                                    m_proofreadNotes, m_labelModel);
    m_workspace = new WorkspaceShell(m_rootSplitter,
                                     {.open = m_openProjectAction,
                                      .create = m_newProjectAction,
                                      .merge = m_mergeProjectsAction,
                                      .recover = m_recoveryController->action(),
                                      .save = m_saveProjectAction,
                                      .undo = m_undoAction,
                                      .redo = m_redoAction,
                                      .pages = m_reorderPagesAction,
                                      .find = m_searchPanel->findAction(),
                                      .imageReview = m_imageReviewAction,
                                      .compare = m_compareWithProjectAction,
                                      .preferences = m_preferencesAction,
                                      .round = m_startProofreadingAction,
                                      .changes = m_showProofreadingChangesAction,
                                      .revision = m_proofreadingController->revisionAction(),
                                      .scripts = m_automationMenu},
                                     this);
    setCentralWidget(m_workspace);
    m_workspace->setRecentProjects(m_sessionStateStore.recentProjectPaths());
    connect(m_workspace, &WorkspaceShell::editingRequested, m_searchPanel, &ProjectSearchPanel::closeSearch);
    connect(m_workspace, &WorkspaceShell::openRecent, this, &MainWindow::requestOpenRecent);
    connect(m_workspace, &WorkspaceShell::reviewToolsToggled, m_proofreadNotes, &ProofreadNotesWidget::setExpanded);
    statusBar()->showMessage(tr("Ready"));
    statusBar()->addPermanentWidget(m_recoveryController->notice());
    m_externalChangeController = new ProjectExternalChangeController(
        this, m_projectController,
        {[this] { return isProjectEditingBlocked(); },
         [this](std::optional<labelqt::services::FileRevision> revision, const QString& error) {
             m_recoveryController->resolveDiskChange(revision, error);
             updateWindowTitle();
         }},
        this);
    statusBar()->addPermanentWidget(m_externalChangeController->notice());
    showPreferenceWarnings();
    restoreLayoutState();
    m_backupTimer = new QTimer(this);
    connect(m_backupTimer, &QTimer::timeout, this, &MainWindow::performAutoBackup);
    configureBackupTimer();
    updateProofreadingStatusUi();
}

MainWindow::~MainWindow()
{
    delete m_externalChangeController;
    m_externalChangeController = nullptr;
    m_labelModel->setLabelsProvider({});
    delete m_automationController;
    m_automationController = nullptr;
    if (qApp != nullptr) {
        qApp->removeEventFilter(this);
    }
    if (m_labelView != nullptr) {
        m_labelView->removeEventFilter(this);
        if (m_labelView->viewport() != nullptr) {
            m_labelView->viewport()->removeEventFilter(this);
        }
    }
    if (m_textEdit != nullptr) {
        m_textEdit->removeEventFilter(this);
    }
}

void MainWindow::closeEvent(QCloseEvent* event)
{
    if (m_automationController->isRunning()) {
        event->ignore();
        return;
    }

    if (!promptToSaveIfDirty()) {
        event->ignore();
        return;
    }

    saveProjectSessionState();
    saveLayoutState();
    saveLabelTableColumnWidths();
    event->accept();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event)
{
    if (watched == m_textEdit && event->type() == QEvent::FocusOut) {
        commitPendingTextEdit();
    }

    if (m_automationShortcutController != nullptr &&
        m_automationShortcutController->handleGlobalShortcut(watched, event)) {
        return true;
    }

    if (m_shortcutController != nullptr && m_shortcutController->handleGlobalShortcut(watched, event)) {
        return true;
    }

    if ((watched == m_labelView || (m_labelView != nullptr && watched == m_labelView->viewport())) &&
        m_shortcutController != nullptr && m_shortcutController->handleLabelViewShortcut(event)) {
        return true;
    }

    return QMainWindow::eventFilter(watched, event);
}

void MainWindow::createActions()
{
    m_newProjectAction = new QAction(tr("&New Project..."), this);
    m_newProjectAction->setShortcut(QKeySequence::New);
    connect(m_newProjectAction, &QAction::triggered, this, &MainWindow::newProject);

    m_openProjectAction = new QAction(tr("&Open LabelPlus Text..."), this);
    m_openProjectAction->setShortcut(QKeySequence::Open);
    connect(m_openProjectAction, &QAction::triggered, this, &MainWindow::openProject);

    m_mergeProjectsAction = new QAction(tr("&Merge Projects..."), this);
    connect(m_mergeProjectsAction, &QAction::triggered, this, &MainWindow::mergeProjects);

    m_reorderPagesAction = new QAction(tr("Manage &Pages..."), this);
    connect(m_reorderPagesAction, &QAction::triggered, this, &MainWindow::reorderPages);

    m_startProofreadingAction = new QAction(tr("Start Proofreading Baseline"), this);
    connect(m_startProofreadingAction, &QAction::triggered, this, &MainWindow::startProofreadingBaseline);

    m_showProofreadingChangesAction = new QAction(tr("Show Proofreading Changes..."), this);
    connect(m_showProofreadingChangesAction, &QAction::triggered, this, &MainWindow::showProofreadingChanges);

    m_compareWithProjectAction = new QAction(tr("Compare With Project..."), this);
    connect(m_compareWithProjectAction, &QAction::triggered, this, &MainWindow::compareWithProject);

    m_saveProjectAction = new QAction(tr("&Save"), this);
    m_saveProjectAction->setShortcut(QKeySequence::Save);
    connect(m_saveProjectAction, &QAction::triggered, this, &MainWindow::saveProject);

    m_saveProjectAsAction = new QAction(tr("Save &As..."), this);
    m_saveProjectAsAction->setShortcut(QKeySequence::SaveAs);
    connect(m_saveProjectAsAction, &QAction::triggered, this, &MainWindow::saveProjectAs);

    m_undoAction = new QAction(tr("&Undo"), this);
    connect(m_undoAction, &QAction::triggered, this, &MainWindow::undoLastOperation);

    m_redoAction = new QAction(tr("&Redo"), this);
    connect(m_redoAction, &QAction::triggered, this, &MainWindow::redoLastOperation);

    m_preferencesAction = new QAction(tr("&Preferences..."), this);
    m_preferencesAction->setShortcut(QKeySequence::Preferences);
    connect(m_preferencesAction, &QAction::triggered, this, &MainWindow::openPreferences);

    m_quitAction = new QAction(tr("&Quit"), this);
    m_quitAction->setShortcut(QKeySequence::Quit);
    connect(m_quitAction, &QAction::triggered, this, &QWidget::close);

    updateEditShortcuts();
    updateUndoRedoActions();
}

void MainWindow::createMenus()
{
    // Some native styles draw menu items with a different palette role from the window.
    menuBar()->setStyleSheet(QStringLiteral(
        "QMenuBar { background-color: palette(window); }"
        "QMenuBar::item { background-color: transparent; color: palette(window-text); }"
        "QMenuBar::item:selected { background-color: palette(highlight); color: palette(highlighted-text); }"
        "QMenuBar::item:disabled { color: palette(mid); }"));
    QMenu* fileMenu = menuBar()->addMenu(tr("&File"));
    fileMenu->addAction(m_newProjectAction);
    fileMenu->addAction(m_openProjectAction);
    fileMenu->addAction(m_mergeProjectsAction);
    m_recentProjectsMenu = fileMenu->addMenu(tr("Recent Projects"));
    updateRecentProjectsMenu();
    fileMenu->addSeparator();
    fileMenu->addAction(m_saveProjectAction);
    fileMenu->addAction(m_saveProjectAsAction);
    fileMenu->addAction(m_recoveryController->action());
    fileMenu->addSeparator();
    fileMenu->addAction(m_preferencesAction);
    fileMenu->addSeparator();
    fileMenu->addAction(m_quitAction);

    QMenu* editMenu = menuBar()->addMenu(tr("&Edit"));
    m_editMenu = editMenu;
    editMenu->addAction(m_undoAction);
    editMenu->addAction(m_redoAction);
    editMenu->addSeparator();
    editMenu->addAction(m_reorderPagesAction);
    m_proofreadingMenu = editMenu->addMenu(tr("Proofreading"));
    m_proofreadingMenu->addAction(m_startProofreadingAction);
    m_proofreadingMenu->addAction(m_showProofreadingChangesAction);
    editMenu->addAction(m_compareWithProjectAction);
    m_imageReviewAction =
        editMenu->addAction(ImageReviewWindow::tr("Image review"), this, &MainWindow::showImageReview);
    m_imageReviewAction->setObjectName("imageReviewAction");

    m_automationMenu = menuBar()->addMenu(tr("Au&tomation"));
    if (m_automationController != nullptr) {
        m_automationController->setMenu(m_automationMenu);
        m_automationController->refreshScripts();
    }

    auto* help = menuBar()->addMenu(tr("&Help"));
    help->addAction(tr("Open Source Licenses..."), this, [this] {
        auto* dialog = new labelqt::ui::LicenseDialog(this);
        dialog->setAttribute(Qt::WA_DeleteOnClose);
        dialog->open();
    })->setObjectName("openLicensesAction");
}

void MainWindow::createCentralWidget()
{
    m_rootSplitter = new QSplitter(Qt::Horizontal, this);
    m_rootSplitter->setChildrenCollapsible(false);

    auto* leftPanel = new QWidget(m_rootSplitter);
    auto* leftLayout = new QVBoxLayout(leftPanel);
    leftLayout->setContentsMargins(8, 8, 8, 8);
    leftLayout->setSpacing(6);

    m_canvas = new ImageCanvas(leftPanel);
    m_canvas->setPreferences(m_preferences);
    m_imagePageViewController->setCanvas(m_canvas);
    leftLayout->addWidget(m_canvas, 1);

    auto* bottomBar = new CanvasBottomBar(leftPanel);
    connect(bottomBar, &CanvasBottomBar::zoomRequested, m_canvas, &ImageCanvas::setZoomPercent);
    connect(bottomBar, &CanvasBottomBar::fitRequested, m_canvas, &ImageCanvas::fitImage);
    const auto displayZoom = [slider = bottomBar->zoomSlider()](int percent) {
        const QSignalBlocker blocker(slider);
        slider->setValue(percent);
    };
    connect(m_imagePageViewController, &ImagePageViewController::viewRestored, bottomBar, displayZoom);
    connect(m_canvas, &ImageCanvas::zoomPercentChanged, bottomBar, displayZoom);
    m_labelModeButton = bottomBar->labelModeButton();
    m_selectionModeButton = bottomBar->selectionModeButton();
    m_insertGroupComboBox = bottomBar->insertGroupComboBox();
    m_previousButton = bottomBar->previousButton();
    m_nextButton = bottomBar->nextButton();
    m_imageComboBox = bottomBar->imageComboBox();
    m_pageSourceLabel = bottomBar->pageSourceLabel();
    m_projectViewController->setWidgets(m_imageComboBox, m_previousButton, m_nextButton, m_pageSourceLabel);
    leftLayout->insertWidget(0, bottomBar->modeBar());
    leftLayout->addWidget(bottomBar);

    auto* rightPanel = new QWidget(m_rootSplitter);
    auto* rightLayout = new QVBoxLayout(rightPanel);
    rightLayout->setContentsMargins(8, 8, 8, 8);
    rightLayout->setSpacing(6);

    auto* groupBar = new QWidget(rightPanel);
    auto* groupLayout = new QHBoxLayout(groupBar);
    groupLayout->setContentsMargins(0, 0, 0, 0);
    groupLayout->setSpacing(6);
    m_groupFilterComboBox = new GroupFilterComboBox(groupBar);
    m_groupFilterComboBox->setIcon(workspaceui::icon("filter", groupBar->palette()));
    m_groupFilterComboBox->setAccessibleName(tr("Group"));
    auto* labelCount = new QLabel(groupBar);
    auto titleFont = labelCount->font();
    titleFont.setWeight(QFont::Medium);
    labelCount->setFont(titleFont);
    groupLayout->addWidget(labelCount);
    groupLayout->addStretch();
    m_tableSymbols = new SpecialSymbolController(groupBar);
    m_tableSymbols->setPreferences(m_preferences);
    groupLayout->addWidget(m_tableSymbols->button());
    m_tableSymbols->button()->hide();
    connect(m_labelTextDelegate, &LabelTextDelegate::editorCreated, m_tableSymbols,
            [symbols = m_tableSymbols](QPlainTextEdit* editor) {
                symbols->attach(editor);
                symbols->button()->show();
            });
    connect(m_labelTextDelegate, &QAbstractItemDelegate::closeEditor, m_tableSymbols->button(), &QWidget::hide);
    groupLayout->addWidget(m_groupFilterComboBox);
    rightLayout->addWidget(groupBar);

    m_rightSplitter = new QSplitter(Qt::Vertical, rightPanel);
    m_rightSplitter->setChildrenCollapsible(false);

    m_labelView = new LabelTableView(m_rightSplitter);
    m_defaultLabelTableFont = m_labelView->font();
    m_labelView->setModel(m_labelModel);
    m_labelView->setItemDelegateForColumn(LabelTableModel::NumberColumn, new LabelNumberDelegate(m_labelView));
    m_labelView->setItemDelegateForColumn(LabelTableModel::TextColumn, m_labelTextDelegate);
    m_labelView->setItemDelegateForColumn(LabelTableModel::GroupColumn, m_labelGroupDelegate);
    m_labelView->setEditTriggers(QAbstractItemView::DoubleClicked | QAbstractItemView::EditKeyPressed);
    m_labelView->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_labelView->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_labelView->setDragEnabled(true);
    m_labelView->setAcceptDrops(true);
    m_labelView->setDropIndicatorShown(true);
    m_labelView->setDragDropMode(QAbstractItemView::InternalMove);
    m_labelView->setDragDropOverwriteMode(false);
    m_labelView->setDefaultDropAction(Qt::MoveAction);
    m_labelView->setContextMenuPolicy(Qt::CustomContextMenu);
    m_labelView->setWordWrap(true);
    m_labelView->verticalHeader()->setVisible(false);
    m_labelView->setColumnWidth(LabelTableModel::NumberColumn, defaultLabelNumberColumnWidth);
    m_labelView->setColumnWidth(LabelTableModel::TextColumn, defaultLabelTextColumnWidth);
    m_labelView->setColumnWidth(LabelTableModel::GroupColumn, defaultLabelGroupColumnWidth);
    restoreLabelTableColumnWidths();
    m_labelTableColumns = new ViewportFittedTableColumns(
        m_labelView,
        {
            {LabelTableModel::NumberColumn, defaultLabelNumberColumnWidth, minimumLabelNumberColumnWidth, false},
            {LabelTableModel::TextColumn, defaultLabelTextColumnWidth, minimumLabelTextColumnWidth, true},
            {LabelTableModel::GroupColumn, defaultLabelGroupColumnWidth, minimumLabelGroupColumnWidth, false},
        },
        this);
    m_labelTableColumns->setColumnsChangedCallback([this]() { resizeLabelRowsToContents(); });
    m_labelTableColumns->fitToViewport();
    m_labelView->setAlternatingRowColors(true);
    m_labelView->setShowGrid(false);
    m_labelView->setFrameShape(QFrame::NoFrame);
    auto* selection = new QLabel(groupBar);
    groupLayout->insertWidget(1, selection);
    auto* batch = workspaceui::tool(groupBar, "ellipsis", tr("Selection actions"));
    groupLayout->addWidget(batch);
    connect(batch, &QToolButton::clicked, this,
            [this, batch] { showSelectionMenu(batch->mapToGlobal(batch->rect().bottomLeft())); });
    m_labelView->installEventFilter(this);
    m_labelView->viewport()->installEventFilter(this);
    auto* labelRowsResizeTimer = new QTimer(m_labelView);
    labelRowsResizeTimer->setSingleShot(true);
    labelRowsResizeTimer->setInterval(0);
    connect(labelRowsResizeTimer, &QTimer::timeout, this, &MainWindow::resizeLabelRowsToContents);
    connect(m_labelView->horizontalHeader(), &QHeaderView::sectionResized, labelRowsResizeTimer,
            [labelRowsResizeTimer]() { labelRowsResizeTimer->start(); });
    connect(m_labelView->horizontalHeader(), &QHeaderView::sectionResized, m_labelTableColumns,
            &ViewportFittedTableColumns::rebalanceFromSectionResize);

    auto* detailsPanel = new QWidget(m_rightSplitter);
    auto* detailsLayout = new QVBoxLayout(detailsPanel);
    detailsLayout->setContentsMargins(0, 0, 0, 0);
    detailsLayout->setSpacing(6);
    // Keep the table viewport stable when switching between single and batch editing.
    auto* editors = new QStackedLayout;
    detailsLayout->addLayout(editors, 1);
    auto* editorPanel = new QWidget(detailsPanel);
    editors->addWidget(editorPanel);
    auto* editorLayout = new QVBoxLayout(editorPanel);
    editorLayout->setContentsMargins(0, 0, 0, 0);
    editorLayout->setSpacing(6);

    auto* labelGroupBar = new QWidget(editorPanel);
    auto* labelGroupLayout = new QHBoxLayout(labelGroupBar);
    labelGroupLayout->setContentsMargins(0, 0, 0, 0);
    labelGroupLayout->setSpacing(6);
    m_labelGroupComboBox = new QComboBox(labelGroupBar);
    auto* title = new QLabel(tr("Translation"), labelGroupBar);
    title->setFont(titleFont);
    labelGroupLayout->addWidget(title, 1);
    auto* locate = workspaceui::tool(labelGroupBar, "locate-fixed", tr("Locate marker"));
    connect(locate, &QToolButton::clicked, this, [this] {
        if (m_currentLabelIndex >= 0)
            m_imagePageViewController->locateLabel(m_currentLabelIndex);
    });
    labelGroupLayout->addWidget(locate);
    m_labelGroupComboBox->setAccessibleName(tr("Label group"));
    m_labelGroupComboBox->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_labelGroupComboBox->setMinimumContentsLength(8);
    labelGroupLayout->addWidget(m_labelGroupComboBox);
    editorLayout->addWidget(labelGroupBar);

    m_textEdit = new QPlainTextEdit(editorPanel);
    m_defaultTextEditFont = m_textEdit->font();
    m_textEdit->setPlaceholderText(tr("Selected label text"));
    m_textEdit->setTabChangesFocus(true);
    m_textEdit->installEventFilter(this);
    editorLayout->addWidget(m_textEdit, 1);
    auto* footer = new QWidget(editorPanel);
    auto* footerLayout = new QHBoxLayout(footer);
    footerLayout->setContentsMargins(0,0,0,0);
    auto* textSize = new QLabel(footer);
    footerLayout->addWidget(textSize);
    m_bottomSymbols = new SpecialSymbolController(footer);
    m_bottomSymbols->setPreferences(m_preferences);
    m_bottomSymbols->attach(m_textEdit);
    footerLayout->addWidget(m_bottomSymbols->button());
    footerLayout->addStretch();
    auto* previous = workspaceui::tool(footer,"chevron-up",tr("Previous label"), true);
    auto* next = workspaceui::tool(footer,"chevron-down",tr("Next label"), true);
    footerLayout->addWidget(previous);
    footerLayout->addWidget(next);
    connect(previous, &QToolButton::clicked, this, &MainWindow::selectPreviousVisibleLabel);
    connect(next, &QToolButton::clicked, this, &MainWindow::selectNextVisibleLabel);
    connect(m_textEdit->document(), &QTextDocument::contentsChanged, textSize, [this, textSize] {
        textSize->setText(tr("%1 characters").arg(m_textEdit->document()->characterCount()-1));
    });
    editorLayout->addWidget(footer);
    auto* batchBar = new QWidget(detailsPanel);
    batchBar->setObjectName("batchLabels");
    auto* batchLayout = new QHBoxLayout(batchBar);
    batchLayout->setContentsMargins(0, 0, 0, 0);
    batchLayout->setAlignment(Qt::AlignTop);
    auto addCommand = [batchBar, batchLayout, this](const QString& icon, const QString& name, auto slot) {
        auto* button = workspaceui::tool(batchBar, icon, name);
        auto* command = new QAction(button->icon(), name, this);
        connect(command, &QAction::triggered, this, slot);
        m_selectionActions.append(command);
        button->setDefaultAction(command);
        batchLayout->addWidget(button);
    };
    addCommand("copy", tr("Copy labels"), &MainWindow::copySelectedLabelsToClipboard);
    addCommand("scissors", tr("Cut labels"), &MainWindow::cutSelectedLabelsToClipboard);
    addCommand("trash-2", tr("Delete selected labels"), &MainWindow::deleteSelectedLabels);
    batchLayout->addStretch();
    auto* assign = workspaceui::tool(batchBar, "tags", tr("Change label group"), true);
    batchLayout->addWidget(assign);
    connect(assign, &QToolButton::clicked, this,
            [this, assign] { showSelectionMenu(assign->mapToGlobal(assign->rect().bottomLeft()), true); });
    editors->addWidget(batchBar);
    auto switchEditor = [this, selection, batch, editors, editorPanel, batchBar, labelCount, locate] {
        const auto count = m_labelView->selectionModel()->selectedRows().size();
        labelCount->setText(tr("Page labels: %1").arg(m_labelModel->rowCount()));
        locate->setEnabled(count == 1);
        selection->setText(count > 1 ? tr("%1 selected").arg(count) : QString());
        batch->setEnabled(count > 0);
        editors->setCurrentWidget(count > 1 ? batchBar : editorPanel);
    };
    connect(m_labelView->selectionModel(), &QItemSelectionModel::selectionChanged, groupBar, switchEditor);
    connect(m_labelModel, &QAbstractItemModel::modelReset, groupBar, switchEditor);
    switchEditor();
    m_proofreadNotes = new ProofreadNotesWidget(detailsPanel);
    m_proofreadNotes->hide();
    detailsLayout->addWidget(m_proofreadNotes);
    m_rightSplitter->setStretchFactor(0, 3);
    m_rightSplitter->setStretchFactor(1, 1);
    rightLayout->addWidget(m_rightSplitter, 1);
    m_searchPanel = new ProjectSearchPanel(
        {[this]() -> const labelqt::core::Project& { return project(); }, [this] { return m_currentImageIndex; },
         [this] { return isProjectEditingBlocked(); }, [this] { commitActiveTextInput(); },
         [this](const labelqt::services::ProjectTextMatch& match) {
             revealLabel(match.imageIndex, match.labelIndex);
             QTextEdit::ExtraSelection highlight;
             highlight.cursor = m_textEdit->textCursor();
             highlight.cursor.setPosition(static_cast<int>(match.start));
             highlight.cursor.setPosition(static_cast<int>(match.start + match.length), QTextCursor::KeepAnchor);
             highlight.format.setBackground(m_textEdit->palette().highlight());
             highlight.format.setForeground(m_textEdit->palette().highlightedText());
             m_textEdit->setExtraSelections({highlight});
         },
         [this] {
             if (m_textEdit)
                 m_textEdit->setExtraSelections({});
         },
         [this](const QByteArray& revision, QVector<labelqt::services::LabelTextReplacement> edits,
                const QString& text) { return m_labelEditController->replaceTexts(revision, std::move(edits), text); }},
        this, rightPanel);
    m_searchPanel->setPreferences(m_preferences);
    rightLayout->addWidget(m_searchPanel, 1);
    connect(m_searchPanel, &ProjectSearchPanel::searchModeChanged, rightPanel,
            [this, groupBar](bool searching) {
        groupBar->setVisible(!searching);
        m_rightSplitter->setVisible(!searching);
        if (!searching)
            m_labelView->setFocus();
    });
    m_editMenu->addSeparator();
    m_editMenu->addActions(m_searchPanel->actions());

    m_rootSplitter->addWidget(leftPanel);
    m_rootSplitter->addWidget(rightPanel);
    m_rootSplitter->setStretchFactor(0, 1);
    m_rootSplitter->setStretchFactor(1, 0);
    m_rootSplitter->setSizes({900, 450});

    m_editorStateController->setWidgets(m_textEdit, m_labelView, m_canvasTextEditController);
    m_shortcutController->setLabelWorkspaceWidgets({m_canvas, m_labelView, m_textEdit});
    m_labelSelectionController->setWidgets(m_labelModel, m_labelView, m_canvas);
    m_labelSelectionController->setCallbacks([this](int labelIndex) { return updateCurrentLabelDetails(labelIndex); },
                                             [this]() {
                                                 m_currentLabelIndex = -1;
                                                 if (m_textEdit != nullptr) {
                                                     m_textEdit->clear();
                                                 }
                                                 resetPendingTextEdit();
                                                 setEditorEnabled(false);
                                             },
                                             [this](int row) { capLabelRowHeight(row); },
                                             [this]() { focusLabelTableSelection(); });

    connect(m_canvas, &ImageCanvas::labelCreateRequested, this, &MainWindow::addLabel);
    connect(m_canvas, &ImageCanvas::labelMoveRequested, this, &MainWindow::moveLabel);
    connect(m_canvas, &ImageCanvas::labelsMoveRequested, this, &MainWindow::moveLabels);
    connect(m_canvas, &ImageCanvas::labelSelected, this, &MainWindow::selectLabel);
    connect(m_canvas, &ImageCanvas::labelClicked, this, &MainWindow::selectLabelFromCanvas);
    connect(m_canvas, &ImageCanvas::emptyAreaClicked, this, &MainWindow::clearCurrentLabelSelection);
    connect(m_canvas, &ImageCanvas::labelTextEditRequested, this, &MainWindow::openCanvasLabelTextEditor);
    connect(m_canvas, &ImageCanvas::labelDeleteRequested, this, &MainWindow::deleteSingleLabelFromCanvas);
    connect(m_canvas, &ImageCanvas::labelHovered, this, &MainWindow::selectLabelFromCanvasHover);
    connect(m_imageComboBox, &QComboBox::currentIndexChanged, this, &MainWindow::selectImage);
    connect(m_previousButton, &QPushButton::clicked, this, &MainWindow::selectPreviousPage);
    connect(m_nextButton, &QPushButton::clicked, this, &MainWindow::selectNextPage);
    connect(m_labelView->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex& current) {
                if (m_isTableEditorShortcutNavigation) {
                    return;
                }
                if (current.isValid()) {
                    const int sourceIndex = m_labelModel->sourceIndexForRow(current.row());
                    updateCurrentLabelDetails(sourceIndex);
                    if (shouldCenterCanvasForTableSelection()) {
                        m_imagePageViewController->locateLabel(sourceIndex);
                    }
                }
            });
    connect(m_labelView->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        if (m_isUpdatingUi || m_isTableEditorShortcutNavigation || m_canvas == nullptr) {
            return;
        }
        const QVector<int> labelIndexes = selectedLabelIndexes();
        m_canvas->setSelectedLabels(labelIndexes);
        if (labelIndexes.isEmpty()) {
            clearCurrentLabelSelection();
        }
        else if (!labelIndexes.contains(m_currentLabelIndex)) {
            updateCurrentLabelDetails(labelIndexes.last());
        }
    });
    connect(m_labelView, &QTableView::customContextMenuRequested, this, &MainWindow::showLabelContextMenu);
    connect(m_textEdit, &QPlainTextEdit::textChanged, this, &MainWindow::updateCurrentLabelText);
    connect(m_labelModel, &LabelTableModel::labelEditRequested, this, &MainWindow::updateLabelFromTable);
    connect(m_labelModel, &LabelTableModel::labelsReorderRequested, this, &MainWindow::reorderLabels);
    connect(m_labelTextDelegate, &LabelTextDelegate::editorHeightHintChanged, this,
            [this](const QPersistentModelIndex& index, int height) {
                if (!index.isValid() || m_labelView == nullptr || index.model() != m_labelModel ||
                    index.column() != LabelTableModel::TextColumn) {
                    return;
                }

                const int row = index.row();
                if (height <= 0) {
                    m_labelView->resizeRowToContents(row);
                    capLabelRowHeight(row);
                    return;
                }

                const int minimumHeight = m_labelView->verticalHeader()->minimumSectionSize();
                const int target = std::max(minimumHeight, height);
                if (m_labelView->rowHeight(row) != target)
                    m_labelView->setRowHeight(row, target);
            });
    connect(m_labelTextDelegate, &LabelTextDelegate::editorTextChanged, this,
            &MainWindow::previewLabelTextFromTableEditor);
    connect(m_labelTextDelegate, &LabelTextDelegate::editorTextPreviewFinished, this,
            &MainWindow::clearLabelTextPreviewFromTableEditor);
    connect(m_labelModeButton, &QToolButton::clicked, this,
            [this]() { m_canvas->setInteractionMode(ImageCanvas::InteractionMode::Label); });
    connect(m_selectionModeButton, &QToolButton::clicked, this, [this]() {
        commitActiveTextInput();
        m_canvas->setInteractionMode(ImageCanvas::InteractionMode::Selection);
    });
    connect(m_canvas, &ImageCanvas::imageCopiedToClipboard, this,
            [this]() { statusBar()->showMessage(tr("Image copied to clipboard."), 3000); });
    connect(m_groupFilterComboBox, &GroupFilterComboBox::selectedGroupsChanged, this, &MainWindow::updateGroupFilter);
    connect(m_labelGroupComboBox, &QComboBox::currentIndexChanged, this, &MainWindow::updateCurrentLabelGroup);
    connect(m_insertGroupComboBox, &QComboBox::currentIndexChanged, this, &MainWindow::updateInsertGroupTextColor);
    connect(bottomBar, &CanvasBottomBar::addGroupRequested, this, &MainWindow::addGroup);
    connect(bottomBar, &CanvasBottomBar::removeGroupRequested, this, &MainWindow::removeGroup);
}

void MainWindow::newProject()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    commitActiveTextInput();
    if (!promptToSaveIfDirty()) {
        return;
    }
    saveProjectSessionState();

    const QString directoryPath = QFileDialog::getExistingDirectory(
        this, tr("Select image folder"),
        m_sessionStateStore.lastFileDialogDirectory(labelqt::services::FileDialogScope::NewProjectImages),
        QFileDialog::ShowDirsOnly);
    if (directoryPath.isEmpty()) {
        return;
    }
    m_sessionStateStore.saveLastFileDialogPath(labelqt::services::FileDialogScope::NewProjectImages, directoryPath);

    const QString projectBaseName = tr("New Translation");
    const QStringList defaultGroups = defaultProjectGroups();
    labelqt::services::NewProjectResult result =
        m_projectController.createProjectFromImageDirectory(directoryPath, projectBaseName, defaultGroups, false);
    if (result.status == labelqt::services::NewProjectResult::Status::ProjectFileExists) {
        QMessageBox messageBox(QMessageBox::Question, tr("Project file already exists"),
                               tr("%1 already exists. Create the project with the next available name instead?")
                                   .arg(result.existingFileName),
                               QMessageBox::NoButton, this);
        messageBox.setAttribute(Qt::WA_DeleteOnClose, false);
        QPushButton* tryAnotherNameButton = messageBox.addButton(tr("Try another name"), QMessageBox::AcceptRole);
        messageBox.addButton(tr("Cancel"), QMessageBox::RejectRole);
        messageBox.exec();
        if (messageBox.clickedButton() != tryAnotherNameButton) {
            return;
        }

        result =
            m_projectController.createProjectFromImageDirectory(directoryPath, projectBaseName, defaultGroups, true);
    }

    if (result.status == labelqt::services::NewProjectResult::Status::NoImages) {
        showMainWindowWarning(this, tr("New project failed"), tr("No supported image files were found in this folder."));
        return;
    }
    if (result.status == labelqt::services::NewProjectResult::Status::Failed) {
        showMainWindowCritical(this, tr("New project failed"), result.error);
        return;
    }
    if (result.status == labelqt::services::NewProjectResult::Status::Created && openProjectFile(result.projectPath)) {
        statusBar()->showMessage(tr("Created %1").arg(result.projectPath), 4000);
    }
}

void MainWindow::openProject()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    commitActiveTextInput();
    if (!promptToSaveIfDirty()) {
        return;
    }
    saveProjectSessionState();

    const QString path = chooseProjectFile();
    if (!path.isEmpty())
        openProjectFile(path);
}

QString MainWindow::chooseProjectFile()
{
    using labelqt::services::FileDialogScope;
    const auto path = QFileDialog::getOpenFileName(
        this, tr("Open LabelPlus text"), m_sessionStateStore.lastFileDialogDirectory(FileDialogScope::OpenProject),
        tr("LabelPlus text (*.txt);;All files (*)"));
    if (!path.isEmpty())
        m_sessionStateStore.saveLastFileDialogPath(FileDialogScope::OpenProject, path);
    return path;
}

void MainWindow::mergeProjects()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    const QStringList paths = QFileDialog::getOpenFileNames(this, tr("Select LabelPlus projects to merge"),
                                                            m_sessionStateStore.lastFileDialogDirectory(
                                                                labelqt::services::FileDialogScope::MergeOpenProjects),
                                                            tr("LabelPlus text (*.txt);;All files (*)"));
    if (paths.isEmpty()) {
        return;
    }
    m_sessionStateStore.saveLastFileDialogPath(labelqt::services::FileDialogScope::MergeOpenProjects, paths.first());

    labelqt::services::ProjectMergePlan mergePlan;
    try {
        mergePlan = m_projectWorkflowController->createMergePlan(paths);
    }
    catch (const std::exception& error) {
        showMainWindowCritical(this, tr("Merge failed"), QString::fromUtf8(error.what()));
        return;
    }

    if (mergePlan.mergedProject.images().isEmpty()) {
        showMainWindowWarning(this, tr("Merge Projects"), tr("No image pages were found in the selected projects."));
        return;
    }

    QVector<int> selectedCandidateIndexes;
    bool openMergedProjectAfterSave = m_sessionStateStore.shouldOpenMergedProjectAfterSave();
    if (mergePlan.conflicts.isEmpty()) {
        showMainWindowInformation(this, tr("Merge Projects"),
                                  tr("No page conflicts were found. The selected projects can be merged directly."));
    }
    else {
        ProjectMergeDialog dialog(mergePlan, m_preferences, this);
        dialog.setShouldOpenMergedProjectAfterSave(openMergedProjectAfterSave);
        if (dialog.exec() != QDialog::Accepted) {
            return;
        }
        openMergedProjectAfterSave = dialog.shouldOpenMergedProjectAfterSave();
        m_sessionStateStore.saveShouldOpenMergedProjectAfterSave(openMergedProjectAfterSave);
        selectedCandidateIndexes = dialog.selectedCandidateIndexes();
    }

    const labelqt::core::Project orderPreviewProject =
        m_projectWorkflowController->mergedProjectPreview(mergePlan, selectedCandidateIndexes);
    PageOrderDialog pageOrderDialog(orderPreviewProject, m_preferences, this);
    if (pageOrderDialog.exec() != QDialog::Accepted) {
        return;
    }

    const QString savePath = QFileDialog::getSaveFileName(this, tr("Save merged LabelPlus text"),
                                                          m_sessionStateStore.lastFileDialogDirectory(
                                                              labelqt::services::FileDialogScope::MergeSaveProject),
                                                          tr("LabelPlus text (*.txt);;All files (*)"));
    if (savePath.isEmpty()) {
        return;
    }
    m_sessionStateStore.saveLastFileDialogPath(labelqt::services::FileDialogScope::MergeSaveProject, savePath);

    if (!promptToSaveIfDirty()) {
        return;
    }
    saveProjectSessionState();

    labelqt::core::Project mergedProject = m_projectWorkflowController->mergedProject(
        std::move(mergePlan), selectedCandidateIndexes, savePath, pageOrderDialog.pageOrder());

    try {
        m_projectWorkflowController->saveProject(mergedProject, savePath);
    }
    catch (const std::exception& error) {
        showMainWindowCritical(this, tr("Merge failed"), QString::fromUtf8(error.what()));
        return;
    }

    if (openMergedProjectAfterSave) {
        if (!openProjectFile(savePath)) {
            statusBar()->showMessage(tr("Merged project saved to %1").arg(savePath), 4000);
        }
    }
    else {
        statusBar()->showMessage(tr("Merged project saved to %1").arg(savePath), 4000);
    }
}

void MainWindow::reorderPages()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    commitActiveTextInput();
    if (project().images().isEmpty()) {
        showMainWindowInformation(this, tr("Manage Pages"), tr("There are no pages to manage."));
        return;
    }

    PageOrderDialog dialog(project(), m_preferences, this, true, m_currentImageIndex);
    dialog.setPendingImageRenameHandler(
        [this](const labelqt::services::ProjectImageRenamePlan& plan) { return executeImageRenamePlan(plan); });
    if (dialog.exec() != QDialog::Accepted) {
        return;
    }

    const labelqt::services::ProjectViewState viewState{
        m_currentImageIndex >= 0 && m_currentImageIndex < project().images().size()
            ? project().images().at(m_currentImageIndex).name
            : QString(),
        m_currentImageIndex,
        m_canvas == nullptr ? 100 : m_canvas->zoomPercent(),
        m_canvas == nullptr ? QPointF(0.5, 0.5) : m_canvas->normalizedViewCenter(),
    };
    m_projectWorkflowController->applyPageOrder(dialog.pageOrder(), viewState);
}

bool MainWindow::executeImageRenamePlan(const labelqt::services::ProjectImageRenamePlan& plan)
{
    if (!plan.isValid()) {
        showMainWindowWarning(this, tr("Rename Images"),
                              plan.error.isEmpty() ? tr("Fix invalid file names before renaming.") : plan.error);
        return false;
    }
    if (!plan.hasChanges()) {
        showMainWindowWarning(this, tr("Rename Images"), tr("There are no image files to rename."));
        return false;
    }

    const int movingFiles = static_cast<int>(std::count_if(plan.items.begin(), plan.items.end(), [](const auto& item) {
        return item.isChanged() && !item.referenceOnly;
    }));
    const int linkedPages = static_cast<int>(std::count_if(
        plan.items.begin(), plan.items.end(), [](const auto& item) { return item.isChanged() && item.referenceOnly; }));
    const int removedPages =
        plan.finalPageOrder ? static_cast<int>(project().images().size() - plan.finalPageOrder->size()) : 0;
    const QMessageBox::StandardButton answer = showMainWindowMessageBox(
        this, movingFiles > 0 ? QMessageBox::Warning : QMessageBox::Question, tr("Rename Images"),
        tr("Rename files: %1\nLink images: %2\nRemove pages: %3\n\nThe displayed page order and pending targets will be saved together. The project is saved before and after applying changes. Undo history is cleared only on success.\n\nContinue?")
            .arg(movingFiles)
            .arg(linkedPages)
            .arg(removedPages),
        QMessageBox::Yes | QMessageBox::No, QMessageBox::No);
    if (answer != QMessageBox::Yes) {
        return false;
    }

    if (project().filePath().isEmpty() && !saveProjectAs()) {
        return false;
    }

    const int oldImageIndex = m_currentImageIndex;
    QString preferredImageName = currentImage() == nullptr ? QString() : currentImage()->name;
    for (const auto& item : plan.items)
        if (item.imageIndex == oldImageIndex && item.included)
            preferredImageName = item.newName;
    const int oldZoomPercent = m_canvas == nullptr ? 100 : m_canvas->zoomPercent();
    const QPointF oldCenter = m_canvas == nullptr ? QPointF(0.5, 0.5) : m_canvas->normalizedViewCenter();
    const int oldLabelIndex = m_currentLabelIndex;
    const QVector<int> oldSelection = m_labelSelectionController->selectedLabelIndexes();
    detachProjectViewsFromProjectData();
    const std::expected<void, QString> result = m_projectWorkflowController->applyImageRename(plan);

    refreshProjectUi();
    const int restoredImageIndex = result ? project().imageIndexByName(preferredImageName) : oldImageIndex;
    if (restoredImageIndex >= 0 && restoredImageIndex < project().images().size()) {
        m_currentImageIndex = restoredImageIndex;
        refreshImageUi();
        if (m_imagePageViewController != nullptr) {
            m_imagePageViewController->restoreViewAfterCurrentImageDisplayed(oldZoomPercent, oldCenter);
        }
        m_labelSelectionController->selectIndexes(oldSelection, oldLabelIndex,
                                                  {LabelSelectionController::SelectionOrigin::Programmatic, false});
    }
    if (!result) {
        showMainWindowCritical(this, tr("Rename failed"), result.error());
        return false;
    }
    statusBar()->showMessage(tr("Updated image files and page references by page order."), 4000);
    return true;
}

void MainWindow::startProofreadingBaseline()
{
    if (m_proofreadingController != nullptr) m_proofreadingController->toggleBaseline();
}

void MainWindow::showProofreadingChanges()
{
    if (m_proofreadingController != nullptr) m_proofreadingController->showChanges();
}

void MainWindow::compareWithProject()
{
    if (m_proofreadingController != nullptr) m_proofreadingController->compareWithProject();
}

void MainWindow::showImageReview()
{
    if (!m_imageReview) {
        m_imageReview = new ImageReviewWindow(m_preferences, this);
        m_imageReview->setAttribute(Qt::WA_DeleteOnClose);
        const auto capturePage = [this] {
            commitActiveTextInput();
            if (currentImage())
                m_imageReview->setProject(project(), m_currentImageIndex);
        };
        connect(m_imageReview, &ImageReviewWindow::projectPageRequested, this, capturePage);
        connect(&m_projectController, &labelqt::services::ProjectController::storageChanged, m_imageReview,
                [this] { m_imageReview->setProjectAvailable(!project().images().isEmpty()); });
        commitActiveTextInput();
        m_imageReview->begin(project(), m_currentImageIndex);
    }
    m_imageReview->show();
    m_imageReview->raise();
    m_imageReview->activateWindow();
}

void MainWindow::showAutomationDiscoveryWarnings(const QStringList& warnings)
{
    if (warnings.isEmpty()) {
        return;
    }

    statusBar()->showMessage(
        tr("Skipped %n invalid automation script(s): %1", nullptr, static_cast<int>(warnings.size()))
            .arg(warnings.first()),
        8000);
}

bool MainWindow::openProjectFile(const QString& path)
{
    if (isProjectEditingBlocked()) {
        return false;
    }

    return loadProjectFile(path, true, tr("Loaded %1").arg(path));
}

bool MainWindow::openMostRecentProject()
{
    const QString path = m_sessionStateStore.mostRecentProjectPath();
    if (path.isEmpty() || !QFileInfo::exists(path))
        return false;

    return loadProjectFile(path, false, tr("Loaded recent project: %1").arg(path));
}

bool MainWindow::loadProjectFile(const QString& path, bool showErrors, const QString& successMessage,
                                 std::optional<labelqt::services::FileRevision> expectedRevision)
{
    m_recoveryController->check(path);
    try {
        detachProjectViewsFromProjectData();
        m_projectController.loadFromFile(path, expectedRevision);
        m_undoStack.clear();
        refreshProjectUi();
        restoreProjectSessionState();
        m_sessionStateStore.addRecentProjectPath(project().filePath());
        updateRecentProjectsMenu();
        const QVector<labelqt::services::MissingProjectImage> missingImages =
            labelqt::services::ProjectImageValidator::missingImages(project());
        if (missingImages.isEmpty()) {
            statusBar()->showMessage(successMessage, 6000);
        }
        else {
            const int missingImageCount = static_cast<int>(missingImages.size());
            statusBar()->showMessage(tr("%n image file(s) are missing.", nullptr, missingImageCount), 8000);
        }
        return true;
    }
    catch (const std::exception& error) {
        refreshProjectUi();
        if (expectedRevision)
            restoreProjectSessionState();
        else
            m_sessionStateStore.removeRecentProjectPath(path);
        updateRecentProjectsMenu();
        if (showErrors) {
            showMainWindowCritical(this, tr("Open failed"), QString::fromUtf8(error.what()));
        }
        return false;
    }
}

QString MainWindow::resolveRecentPath(const QString& path)
{
    if (QFileInfo::exists(path))
        return path;

    QMessageBox box(QMessageBox::Warning, tr("Open failed"), tr("%1 does not exist.").arg(path), QMessageBox::Cancel,
                    this);
    box.setTextFormat(Qt::PlainText);
    auto* locate = box.addButton(tr("Locate project..."), QMessageBox::AcceptRole);
    auto* remove = box.addButton(tr("Remove from recent projects"), QMessageBox::DestructiveRole);
    box.setDefaultButton(QMessageBox::Cancel);
    box.exec();
    if (box.clickedButton() == locate)
        return chooseProjectFile();
    if (box.clickedButton() == remove) {
        m_sessionStateStore.removeRecentProjectPath(path);
        updateRecentProjectsMenu();
    }
    return {};
}

void MainWindow::requestOpenRecent(const QString& path)
{
    if (path.isEmpty() || isProjectEditingBlocked()) {
        return;
    }

    // Saving can rebuild this menu too, so leave the action's trigger stack first.
    QTimer::singleShot(0, this, [this, path]() {
        if (isProjectEditingBlocked())
            return;
        const auto target = resolveRecentPath(path);
        if (target.isEmpty() || isProjectEditingBlocked() || !promptToSaveIfDirty())
            return;
        saveProjectSessionState();
        if (openProjectFile(target) && target != path) {
            m_sessionStateStore.removeRecentProjectPath(path);
            updateRecentProjectsMenu();
        }
    });
}

void MainWindow::openPreferences()
{
    if (m_preferenceDialog) {
        if (m_preferenceDialog->isMinimized())
            m_preferenceDialog->showNormal();
        m_preferenceDialog->raise();
        m_preferenceDialog->activateWindow();
        return;
    }
    if (m_automationController != nullptr) {
        m_automationController->refreshScripts();
    }

    auto* dialog =
        new PreferenceDialog(labelqt::core::AppPreferences::defaultFilePath(), m_preferences,
                             m_automationController == nullptr ? QVector<labelqt::services::AutomationScript>{}
                                                               : m_automationController->scripts(),
                             this);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    m_preferenceDialog = dialog;
    connect(dialog, &PreferenceDialog::preferencesApplied, this, &MainWindow::applyPreferences);
    dialog->show();
    dialog->raise();
    dialog->activateWindow();
}

bool MainWindow::saveProject()
{
    if (isProjectEditingBlocked()) {
        return false;
    }

    if (project().isEmpty()) {
        return true;
    }

    commitActiveTextInput();

    if (project().filePath().isEmpty()) {
        return saveProjectAs();
    }

    try {
        m_projectController.save();
        updateWindowTitle();
        statusBar()->showMessage(tr("Saved %1").arg(project().filePath()), 4000);
        return true;
    }
    catch (const labelqt::services::ProjectFileConflict& conflict) {
        const bool saved = m_recoveryController->resolveSaveConflict(conflict);
        updateWindowTitle();
        return saved;
    }
    catch (const std::exception& error) {
        showMainWindowCritical(this, tr("Save failed"), QString::fromUtf8(error.what()));
        return false;
    }
}

bool MainWindow::saveProjectAs()
{
    if (isProjectEditingBlocked()) {
        return false;
    }

    if (project().isEmpty()) {
        return true;
    }

    commitActiveTextInput();

    QString defaultSavePath = project().filePath();
    const QString lastDialogDirectory =
        m_sessionStateStore.lastFileDialogDirectory(labelqt::services::FileDialogScope::SaveProject);
    if (!lastDialogDirectory.isEmpty()) {
        const QString fileName = QFileInfo(project().filePath()).fileName();
        defaultSavePath = fileName.isEmpty() ? lastDialogDirectory : QDir(lastDialogDirectory).filePath(fileName);
    }

    const QString path = QFileDialog::getSaveFileName(this, tr("Save LabelPlus text"), defaultSavePath,
                                                      tr("LabelPlus text (*.txt);;All files (*)"));
    if (path.isEmpty()) {
        return false;
    }
    m_sessionStateStore.saveLastFileDialogPath(labelqt::services::FileDialogScope::SaveProject, path);

    try {
        m_projectController.saveAs(path);
        m_sessionStateStore.addRecentProjectPath(project().filePath());
        updateRecentProjectsMenu();
        updateWindowTitle();
        statusBar()->showMessage(tr("Saved %1").arg(project().filePath()), 4000);
        return true;
    }
    catch (const labelqt::services::ProjectFileConflict& conflict) {
        const bool saved = m_recoveryController->resolveSaveConflict(conflict);
        updateWindowTitle();
        return saved;
    }
    catch (const std::exception& error) {
        showMainWindowCritical(this, tr("Save failed"), QString::fromUtf8(error.what()));
        return false;
    }
}

void MainWindow::addGroup()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    bool ok = false;
    const QString group =
        QInputDialog::getText(this, tr("Add group"), tr("Group name:"), QLineEdit::Normal, QString(), &ok).trimmed();
    if (!ok || group.isEmpty()) {
        return;
    }
    if (m_labelEditController == nullptr) {
        return;
    }

    const labelqt::services::LabelEditResult result = m_labelEditController->addGroup(group);
    if (!result.changed) {
        return;
    }

    m_insertGroupComboBox->setCurrentText(group);
}

void MainWindow::removeGroup()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    const QString group = m_insertGroupComboBox->currentText();
    if (group.isEmpty() || project().groups().size() <= 1) {
        return;
    }

    QString fallback;
    for (const QString& candidate : project().groups()) {
        if (candidate != group) {
            fallback = candidate;
            break;
        }
    }
    if (fallback.isEmpty()) {
        return;
    }
    if (m_labelEditController == nullptr) {
        return;
    }

    const int labelCount = labelCountForGroup(group);
    if (labelCount > 0) {
        const QColor groupColor = colorForGroup(group);
        const QString coloredGroup = groupColor.isValid()
                                         ? QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>")
                                               .arg(groupColor.name(), group.toHtmlEscaped())
                                         : group.toHtmlEscaped();
        const QString coloredFallback = colorForGroup(fallback).isValid()
                                            ? QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>")
                                                  .arg(colorForGroup(fallback).name(), fallback.toHtmlEscaped())
                                            : fallback.toHtmlEscaped();
        QMessageBox confirmBox(this);
        confirmBox.setWindowTitle(tr("Remove group"));
        confirmBox.setTextFormat(Qt::RichText);
        confirmBox.setIcon(QMessageBox::Warning);
        confirmBox.setText(tr("Do you want to remove the %1 group? %n label(s) in this group will be moved to %2.",
                              nullptr, labelCount)
                               .arg(coloredGroup, coloredFallback));
        confirmBox.setStandardButtons(QMessageBox::Yes | QMessageBox::No);
        confirmBox.setDefaultButton(QMessageBox::No);
        confirmBox.setAttribute(Qt::WA_DeleteOnClose, false);
        if (confirmBox.exec() != QMessageBox::Yes) {
            return;
        }
    }

    const labelqt::services::LabelEditResult result = m_labelEditController->removeGroup(group, fallback);
    if (!result.changed) {
        return;
    }

    m_insertGroupComboBox->setCurrentText(fallback);
}

void MainWindow::updateGroupFilter(const QStringList& groups)
{
    if (m_isUpdatingUi) {
        return;
    }

    commitActiveTextInput();
    commitCanvasLabelTextEditor();
    const QVector<int> previousSelectedIndexes = selectedLabelIndexes();
    m_labelModel->setGroupFilter(groups);
    m_canvas->setVisibleGroups(groups);
    resizeLabelRowsToContents();

    if (!previousSelectedIndexes.isEmpty()) {
        selectLabelIndexes(previousSelectedIndexes, m_currentLabelIndex);
    }
    else if (m_currentLabelIndex >= 0 && m_labelModel->rowForSourceIndex(m_currentLabelIndex) < 0) {
        clearCurrentLabelSelection();
    }
}

void MainWindow::selectImage(int index)
{
    if (m_isUpdatingUi || index < 0 || index >= project().images().size()) {
        return;
    }

    commitActiveTextInput();
    commitCanvasLabelTextEditor();
    commitPendingTextEdit();
    saveProjectSessionState();
    m_currentImageIndex = index;
    m_currentLabelIndex = -1;
    refreshImageUi();
}

void MainWindow::selectLabel(int index)
{
    const QScopedValueRollback updatingUi(m_isUpdatingUi, true);
    const bool selected = m_labelSelectionController != nullptr && m_labelSelectionController->selectSingle(index);
    setEditorEnabled(selected && !m_automationEditingBlocked);
}

void MainWindow::selectLabelFromCanvas(int index, Qt::KeyboardModifiers modifiers)
{
    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || index < 0 || index >= image->labels.size()) {
        clearCurrentLabelSelection();
        return;
    }

    if ((modifiers & Qt::ControlModifier) != Qt::NoModifier && (modifiers & Qt::ShiftModifier) == Qt::NoModifier) {
        QVector<int> sourceIndexes = selectedLabelIndexes();
        if (sourceIndexes.contains(index)) {
            sourceIndexes.removeAll(index);
        }
        else {
            sourceIndexes.append(index);
        }
        selectLabelIndexes(sourceIndexes, sourceIndexes.contains(index) ? index : -1);
        return;
    }

    if ((modifiers & Qt::ShiftModifier) == Qt::NoModifier || m_currentLabelIndex < 0 ||
        m_currentLabelIndex >= image->labels.size()) {
        selectLabel(index);
        return;
    }

    const int anchorRow = m_labelModel->rowForSourceIndex(m_currentLabelIndex);
    const int targetRow = m_labelModel->rowForSourceIndex(index);
    if (anchorRow < 0 || targetRow < 0) {
        selectLabel(index);
        return;
    }

    const int firstRow = std::min(anchorRow, targetRow);
    const int lastRow = std::max(anchorRow, targetRow);
    const QVector<int> sourceIndexes = m_labelModel->labelContext().sourceIndexesInVisibleRowRange(firstRow, lastRow);
    selectLabelIndexes(sourceIndexes, index);
}

void MainWindow::selectLabelFromCanvasHover(int index)
{
    if (!isProofreadingModeActive() || index < 0 || m_labelSelectionController == nullptr) {
        return;
    }
    const Qt::KeyboardModifiers modifiers = QApplication::keyboardModifiers();
    if ((modifiers & (Qt::ControlModifier | Qt::ShiftModifier)) != Qt::NoModifier ||
        selectedLabelIndexes().size() >= 2) {
        return;
    }

    const labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || index >= image->labels.size() || !isLabelVisibleByGroupFilter(image->labels.at(index))) {
        return;
    }

    const QScopedValueRollback updatingUi(m_isUpdatingUi, true);
    const bool selected = m_labelSelectionController->selectSingle(
        index, {LabelSelectionController::SelectionOrigin::CanvasHover, false});
    setEditorEnabled(selected && !m_automationEditingBlocked);
}

void MainWindow::addLabel(QPointF normalizedPosition)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    if (currentImage() == nullptr || m_labelEditController == nullptr) {
        return;
    }

    QString group = m_insertGroupComboBox->currentText();
    if (group.isEmpty() && !project().groups().isEmpty()) {
        group = project().groups().first();
    }
    if (group.isEmpty()) {
        return;
    }
    if (!isGroupVisibleByFilter(group)) {
        statusBar()->showMessage(tr("The insert group is hidden by the current filter."), 4000);
        return;
    }

    const labelqt::services::LabelEditResult result = m_labelEditController->addLabel(
        m_currentImageIndex, labelqt::core::Label(QString(), group, normalizedPosition));
    if (!result.changed) {
        return;
    }
    refreshLabelViews();
    selectLabel(result.selectedLabelIndex);
}

labelqt::services::ClipboardLabels MainWindow::selectedVisibleClipboardLabels() const
{
    const labelqt::core::ImageEntry* image = currentImage();
    QVector<int> labelIndexes = selectedVisibleLabelIndexes();
    labelqt::services::ClipboardLabels copiedLabels;
    if (image == nullptr || labelIndexes.isEmpty()) {
        return copiedLabels;
    }

    copiedLabels.sourceImageName = image->name.isEmpty() ? image->path : image->name;
    copiedLabels.labels.reserve(labelIndexes.size());
    for (int labelIndex : std::as_const(labelIndexes)) {
        copiedLabels.labels.append(image->labels.at(labelIndex));
    }
    return copiedLabels;
}

void MainWindow::copySelectedLabelsToClipboard()
{
    labelqt::services::ClipboardLabels copiedLabels = selectedVisibleClipboardLabels();
    if (copiedLabels.labels.isEmpty()) {
        return;
    }
    copiedLabels.pasteBehavior = labelqt::services::ClipboardLabels::PasteBehavior::OffsetOnPaste;

    QApplication::clipboard()->setMimeData(labelqt::services::LabelClipboardService::createMimeData(copiedLabels));
    statusBar()->showMessage(tr("Copied %n label(s).", nullptr, static_cast<int>(copiedLabels.labels.size())), 3000);
}

void MainWindow::copyToClipboard()
{
    if (m_canvas != nullptr && m_canvas->interactionMode() == ImageCanvas::InteractionMode::Selection) {
        if (m_canvas->copyImageToClipboard()) {
            statusBar()->showMessage(tr("Image copied to clipboard."), 3000);
        }
        return;
    }

    copySelectedLabelsToClipboard();
}

void MainWindow::cutSelectedLabelsToClipboard()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    labelqt::services::ClipboardLabels cutLabels = selectedVisibleClipboardLabels();
    const QVector<int> labelIndexes = selectedVisibleLabelIndexes();
    if (cutLabels.labels.isEmpty() || labelIndexes.isEmpty() || currentImage() == nullptr ||
        m_labelEditController == nullptr) {
        return;
    }

    const labelqt::services::LabelEditResult result =
        m_labelEditController->deleteLabels(m_currentImageIndex, labelIndexes);
    if (!result.changed) {
        return;
    }

    cutLabels.pasteBehavior = labelqt::services::ClipboardLabels::PasteBehavior::PreservePositionOnPaste;
    QApplication::clipboard()->setMimeData(labelqt::services::LabelClipboardService::createMimeData(cutLabels));
    refreshLabelViews();
    clearCurrentLabelSelection();
    statusBar()->showMessage(tr("Cut %n label(s).", nullptr, static_cast<int>(cutLabels.labels.size())), 3000);
}

void MainWindow::pasteLabelsFromClipboard()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || m_labelEditController == nullptr) {
        return;
    }

    labelqt::services::ClipboardLabels clipboardLabels =
        labelqt::services::LabelClipboardService::readMimeData(QApplication::clipboard()->mimeData());
    if (clipboardLabels.labels.isEmpty()) {
        return;
    }

    const QSet<QString> visibleGroups = visibleGroupSet();
    clipboardLabels.labels.erase(
        std::remove_if(clipboardLabels.labels.begin(), clipboardLabels.labels.end(),
                       [&visibleGroups](const labelqt::core::Label& label) {
                           return label.isDeleted() || !visibleGroups.contains(label.group());
                       }),
        clipboardLabels.labels.end());
    if (clipboardLabels.labels.isEmpty()) {
        return;
    }

    const QString currentImageName = image->name.isEmpty() ? image->path : image->name;
    const bool sameSourceImage = clipboardLabels.sourceImageName == currentImageName;
    const labelqt::services::LabelPastePlanner::PasteBehavior pasteBehavior =
        clipboardLabels.pasteBehavior == labelqt::services::ClipboardLabels::PasteBehavior::PreservePositionOnPaste ||
                !sameSourceImage
            ? labelqt::services::LabelPastePlanner::PasteBehavior::PreservePositionOnPaste
            : labelqt::services::LabelPastePlanner::PasteBehavior::OffsetOnPaste;
    labelqt::services::LabelPastePlanner::PasteOptions pasteOptions;
    pasteOptions.behavior = pasteBehavior;
    if (m_canvas != nullptr) {
        pasteOptions.anchorPosition = m_canvas->normalizedCursorImagePosition();
    }
    QVector<labelqt::core::Label> pastedLabels =
        labelqt::services::LabelPastePlanner::labelsAdjustedForPaste(clipboardLabels.labels, *image, visibleGroups,
                                                                     pasteOptions);
    const QVector<int> selectedIndexes = selectedVisibleLabelIndexes();
    const int insertAfterLabelIndex =
        selectedIndexes.isEmpty() ? -1 : *std::max_element(selectedIndexes.cbegin(), selectedIndexes.cend());
    const labelqt::services::LabelEditResult result =
        m_labelEditController->pasteLabels(m_currentImageIndex, std::move(pastedLabels), insertAfterLabelIndex);
    if (!result.changed) {
        return;
    }

    refreshLabelViews();
    selectLabelIndexes(result.selectedLabelIndexes, result.selectedLabelIndex);
    statusBar()->showMessage(tr("Pasted %n label(s).", nullptr, static_cast<int>(result.selectedLabelIndexes.size())),
                             3000);
}

void MainWindow::deleteSelectedLabels()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    const QVector<int> labelIndexes = selectedLabelIndexes();
    if (currentImage() == nullptr || labelIndexes.isEmpty() || m_labelEditController == nullptr) {
        return;
    }

    const labelqt::services::LabelEditResult result =
        m_labelEditController->deleteLabels(m_currentImageIndex, labelIndexes);
    if (!result.changed) {
        return;
    }

    refreshLabelViews();
    clearCurrentLabelSelection();
}

void MainWindow::deleteSingleLabelFromCanvas(int index)
{
    if (isProjectEditingBlocked() || currentImage() == nullptr || m_labelEditController == nullptr) {
        return;
    }
    if (index < 0 || index >= currentImage()->labels.size() || currentImage()->labels.at(index).isDeleted()) {
        return;
    }

    QVector<int> preservedSelection = selectedLabelIndexes();
    preservedSelection.erase(std::remove(preservedSelection.begin(), preservedSelection.end(), index),
                             preservedSelection.end());
    const int primarySelection = preservedSelection.contains(m_currentLabelIndex)
                                     ? m_currentLabelIndex
                                     : (preservedSelection.isEmpty() ? -1 : preservedSelection.last());

    const labelqt::services::LabelEditResult result =
        m_labelEditController->deleteLabels(m_currentImageIndex, QVector<int>{index});
    if (!result.changed) {
        return;
    }

    refreshLabelViews();
    if (preservedSelection.isEmpty()) {
        clearCurrentLabelSelection();
    }
    else {
        selectLabelIndexes(preservedSelection, primarySelection);
    }
}

void MainWindow::changeSelectedLabelsGroup(const QString& group)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    const QVector<int> labelIndexes = selectedLabelIndexes();
    if (currentImage() == nullptr || labelIndexes.isEmpty() || m_labelEditController == nullptr) {
        return;
    }

    const labelqt::services::LabelEditResult result =
        m_labelEditController->changeLabelsGroup(m_currentImageIndex, labelIndexes, group);
    if (!result.changed) {
        return;
    }

    refreshLabelViews();
    if (m_labelModel->rowForSourceIndex(result.selectedLabelIndex) >= 0) {
        selectLabel(result.selectedLabelIndex);
    }
    else {
        clearCurrentLabelSelection();
    }
}

void MainWindow::showLabelContextMenu(const QPoint& position)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    const QModelIndex clickedIndex = m_labelView->indexAt(position);
    if (clickedIndex.isValid() && !m_labelView->selectionModel()->isSelected(clickedIndex)) {
        m_labelView->selectRow(clickedIndex.row());
    }

    showSelectionMenu(m_labelView->viewport()->mapToGlobal(position));
}

void MainWindow::showSelectionMenu(const QPoint& globalPosition, bool groupsOnly)
{
    if (isProjectEditingBlocked() || selectedLabelIndexes().isEmpty())
        return;

    QMenu menu(this);
    if (!groupsOnly) {
        menu.addActions(m_selectionActions);
        m_automationController->addSelectionCommands(menu);
        menu.addSeparator();
    }

    for (const QString& group : project().groups()) {
        auto* action = menu.addAction(QString(group).replace('&', "&&"));
        const QColor color = colorForGroup(group);
        if (color.isValid()) {
            QPixmap swatch(14, 14);
            swatch.fill(color);
            action->setIcon(QIcon(swatch));
        }
        connect(action, &QAction::triggered, this, [this, group] { changeSelectedLabelsGroup(group); });
    }

    menu.exec(globalPosition);
}

void MainWindow::reorderLabels(QVector<int> sourceIndexes, int visibleDropRow)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || sourceIndexes.isEmpty() || m_labelEditController == nullptr) {
        return;
    }

    const int visibleRowCount = m_labelModel->rowCount();
    visibleDropRow = std::clamp(visibleDropRow, 0, visibleRowCount);
    int insertBeforeSourceIndex = static_cast<int>(image->labels.size());
    if (visibleDropRow < visibleRowCount) {
        insertBeforeSourceIndex = m_labelModel->sourceIndexForRow(visibleDropRow);
        if (insertBeforeSourceIndex < 0) {
            return;
        }
    }

    const labelqt::services::LabelEditResult result =
        m_labelEditController->reorderLabels(m_currentImageIndex, sourceIndexes, insertBeforeSourceIndex);
    if (!result.changed) {
        return;
    }

    refreshCurrentLabelUi();
    selectLabelIndexes(result.selectedLabelIndexes);
}

void MainWindow::updateCurrentLabelText()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    if (m_isUpdatingUi) {
        return;
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || m_currentLabelIndex < 0 || m_currentLabelIndex >= image->labels.size()) {
        return;
    }

    const QString newText = m_textEdit->toPlainText();
    if (image->labels.at(m_currentLabelIndex).text() == newText) {
        return;
    }

    if (m_pendingTextEditImageIndex < 0 || m_pendingTextEditLabelIndex < 0) {
        m_pendingTextEditImageIndex = m_currentImageIndex;
        m_pendingTextEditLabelIndex = m_currentLabelIndex;
        m_pendingTextEditOldText = image->labels.at(m_currentLabelIndex).text();
    }

    if (m_labelEditController != nullptr) {
        m_labelEditController->setLabelText(m_currentImageIndex, m_currentLabelIndex, newText, false);
    }
    refreshCanvasLabels();
    m_labelModel->labelChanged(m_currentLabelIndex);
    const int visibleRow = m_labelModel->rowForSourceIndex(m_currentLabelIndex);
    if (visibleRow >= 0) {
        m_labelView->resizeRowToContents(visibleRow);
        capLabelRowHeight(visibleRow);
    }
}

bool MainWindow::updateCurrentLabelDetails(int index)
{
    m_textEdit->setExtraSelections({});
    if (!m_isUpdatingUi && m_canvasTextEditController != nullptr && m_canvasTextEditController->labelIndex() >= 0 &&
        m_canvasTextEditController->labelIndex() != index) {
        commitCanvasLabelTextEditor();
    }

    if (!m_isUpdatingUi &&
        (m_pendingTextEditImageIndex != m_currentImageIndex || m_pendingTextEditLabelIndex != index)) {
        commitPendingTextEdit();
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || index < 0 || index >= image->labels.size()) {
        return false;
    }

    const bool wasUpdatingUi = m_isUpdatingUi;
    m_isUpdatingUi = true;
    m_currentLabelIndex = index;
    m_textEdit->setPlainText(image->labels.at(index).text());
    m_labelGroupComboBox->setCurrentText(image->labels.at(index).group());
    setEditorEnabled(!m_automationEditingBlocked);
    m_isUpdatingUi = wasUpdatingUi;
    updateProofreadingStatusUi();
    return true;
}

void MainWindow::commitActiveTextInput()
{
    if (m_editorStateController != nullptr) {
        m_editorStateController->commitActive();
    }
}

void MainWindow::commitPendingTextEdit()
{
    if (m_pendingTextEditImageIndex < 0 || m_pendingTextEditLabelIndex < 0 || m_labelEditController == nullptr) {
        return;
    }

    if (m_pendingTextEditImageIndex >= project().images().size()) {
        resetPendingTextEdit();
        return;
    }

    const labelqt::core::ImageEntry& image = project().images().at(m_pendingTextEditImageIndex);
    if (m_pendingTextEditLabelIndex >= image.labels.size()) {
        resetPendingTextEdit();
        return;
    }

    const QString currentText = image.labels.at(m_pendingTextEditLabelIndex).text();
    if (currentText != m_pendingTextEditOldText) {
        m_labelEditController->registerLabelTextUndo(m_pendingTextEditImageIndex, m_pendingTextEditLabelIndex,
                                                     m_pendingTextEditOldText, currentText);
    }
    resetPendingTextEdit();
}

void MainWindow::resetPendingTextEdit()
{
    m_pendingTextEditImageIndex = -1;
    m_pendingTextEditLabelIndex = -1;
    m_pendingTextEditOldText.clear();
}

void MainWindow::refreshLabelTableView()
{
    m_labelModel->refresh();
    resizeLabelRowsToContents();
}

void MainWindow::refreshLabelViews()
{
    refreshLabelTableView();
    refreshCanvasLabels();
}

void MainWindow::clearCurrentLabelSelection()
{
    if (m_labelSelectionController != nullptr) {
        m_labelSelectionController->clearSelection();
        return;
    }
    m_currentLabelIndex = -1;
    m_textEdit->clear();
    resetPendingTextEdit();
    setEditorEnabled(false);
}

void MainWindow::updateCurrentLabelGroup(int index)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    if (m_isUpdatingUi || index < 0) {
        return;
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || m_currentLabelIndex < 0 || m_currentLabelIndex >= image->labels.size()) {
        return;
    }

    const QString oldGroup = image->labels.at(m_currentLabelIndex).group();
    const QString newGroup = m_labelGroupComboBox->itemText(index);
    if (oldGroup == newGroup) {
        return;
    }

    if (m_labelEditController == nullptr) {
        return;
    }
    const labelqt::services::LabelEditResult result =
        m_labelEditController->setLabelGroup(m_currentImageIndex, m_currentLabelIndex, newGroup);
    if (!result.changed) {
        return;
    }
    refreshLabelViews();
    selectLabel(m_currentLabelIndex);
}

void MainWindow::updateLabelFromTable(int sourceIndex, int column, QVariant newValue)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    commitPendingTextEdit();

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || sourceIndex < 0 || sourceIndex >= image->labels.size() ||
        m_labelEditController == nullptr) {
        return;
    }

    const auto session = m_projectController.documentSession();
    const auto pageId = image->id;
    const auto labelId = image->labels.at(sourceIndex).id();
    const bool updateDetails = sourceIndex != m_suppressedTableCommitSelectionSourceIndex;
    // Commit to the document before navigation/save; defer view resets until commitData returns.
    if (column == LabelTableModel::TextColumn) {
        m_labelEditController->setLabelText(m_currentImageIndex, sourceIndex, newValue.toString());
        m_canvas->clearLabelTextPreview(sourceIndex);
    }
    else if (column == LabelTableModel::GroupColumn) {
        m_labelEditController->setLabelGroup(m_currentImageIndex, sourceIndex, newValue.toString());
    }
    else {
        return;
    }

    QTimer::singleShot(0, this, [this, session, pageId, labelId, column, updateDetails]() {
        const auto* page = currentImage();
        if (m_projectController.documentSession() != session || page == nullptr || page->id != pageId) {
            return;
        }
        const auto it = std::find_if(page->labels.cbegin(), page->labels.cend(),
                                     [labelId](const auto& label) { return label.id() == labelId; });
        if (it == page->labels.cend()) {
            return;
        }
        const int index = static_cast<int>(it - page->labels.cbegin());
        if (column == LabelTableModel::TextColumn) {
            const bool hasEditor = m_editorStateController->hasActiveLabelTextEditor(
                m_currentImageIndex, index,
                m_labelModel->index(m_labelModel->rowForSourceIndex(index), LabelTableModel::TextColumn));
            // dataChanged would reset a replacement editor to the committed text.
            if (!hasEditor) {
                m_labelModel->labelChanged(index);
            }
            refreshCanvasLabels();
            if (updateDetails && index == m_currentLabelIndex && !hasEditor &&
                m_editorStateController->activeMode() == EditorStateController::Mode::None) {
                const QScopedValueRollback updatingUi(m_isUpdatingUi, true);
                updateCurrentLabelDetails(index);
            }
        }
        else if (isLabelVisibleByGroupFilter(*it) && m_labelModel->rowForSourceIndex(index) >= 0) {
            // A model reset would discard an editor opened since the group commit.
            if (index == m_currentLabelIndex) {
                const QSignalBlocker blocker(m_labelGroupComboBox);
                m_labelGroupComboBox->setCurrentText(it->group());
            }
            m_labelModel->groupChanged(index);
            refreshCanvasLabels();
        }
        else {
            commitActiveTextInput();
            const auto selection = selectedLabelIndexes();
            const int primary = m_currentLabelIndex;
            const QScopedValueRollback updatingUi(m_isUpdatingUi, true);
            refreshLabelViews();
            m_labelSelectionController->selectIndexes(selection, primary,
                                                      {LabelSelectionController::SelectionOrigin::Programmatic, false});
        }
    });
}

void MainWindow::previewLabelTextFromTableEditor(QPersistentModelIndex index, const QString& text)
{
    if (!index.isValid() || index.model() != m_labelModel || index.column() != LabelTableModel::TextColumn) {
        return;
    }

    if (m_canvas == nullptr) {
        return;
    }

    const int sourceIndex = m_labelModel->sourceIndexForRow(index.row());
    if (sourceIndex < 0) {
        return;
    }

    m_canvas->setLabelTextPreview(sourceIndex, text);
}

void MainWindow::clearLabelTextPreviewFromTableEditor(QPersistentModelIndex index)
{
    if (!index.isValid() || index.model() != m_labelModel || index.column() != LabelTableModel::TextColumn ||
        m_canvas == nullptr) {
        return;
    }

    const int sourceIndex = m_labelModel->sourceIndexForRow(index.row());
    if (sourceIndex >= 0 &&
        !m_editorStateController->hasActiveLabelTextEditor(m_currentImageIndex, sourceIndex, index)) {
        m_canvas->clearLabelTextPreview(sourceIndex);
    }
}

void MainWindow::openCanvasLabelTextEditor(int index)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || m_canvas == nullptr || m_canvasTextEditController == nullptr ||
        m_labelEditController == nullptr || index < 0 || index >= image->labels.size() ||
        !isLabelVisibleByGroupFilter(image->labels.at(index))) {
        return;
    }

    commitCanvasLabelTextEditor();
    m_canvas->setSelectedLabelTextBubblesVisible(false);
    selectLabel(index);

    m_canvasTextEditController->open(m_canvas, m_currentImageIndex, index, image->labels.at(index).text(),
                                     m_textEdit != nullptr ? m_textEdit->font() : font());
}

void MainWindow::commitCanvasLabelTextEditor()
{
    if (m_canvasTextEditController != nullptr) {
        m_canvasTextEditController->commit();
    }
}

void MainWindow::cancelCanvasLabelTextEditor()
{
    if (m_canvasTextEditController != nullptr) {
        m_canvasTextEditController->cancel();
    }
}

void MainWindow::closeCanvasLabelTextEditor()
{
    if (m_canvasTextEditController != nullptr) {
        m_canvasTextEditController->close();
    }
}

void MainWindow::moveLabel(int index, QPointF normalizedPosition)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || index < 0 || index >= image->labels.size()) {
        return;
    }

    if (m_labelEditController == nullptr) {
        return;
    }

    const labelqt::services::LabelEditResult result =
        m_labelEditController->setLabelPosition(m_currentImageIndex, index, normalizedPosition);
    if (!result.changed) {
        refreshCanvasLabels();
        selectLabel(index);
        return;
    }

    refreshCanvasLabels();
    selectLabel(index);
}

void MainWindow::moveLabels(QVector<int> indexes, QVector<QPointF> normalizedPositions)
{
    if (isProjectEditingBlocked()) {
        return;
    }

    labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr || indexes.size() != normalizedPositions.size() || indexes.isEmpty() ||
        m_labelEditController == nullptr) {
        return;
    }

    QVector<int> visibleIndexes;
    QVector<QPointF> visiblePositions;
    visibleIndexes.reserve(indexes.size());
    visiblePositions.reserve(indexes.size());
    for (int i = 0; i < indexes.size(); ++i) {
        const int labelIndex = indexes.at(i);
        if (labelIndex < 0 || labelIndex >= image->labels.size() ||
            !isLabelVisibleByGroupFilter(image->labels.at(labelIndex))) {
            continue;
        }
        visibleIndexes.append(labelIndex);
        visiblePositions.append(normalizedPositions.at(i));
    }
    if (visibleIndexes.isEmpty()) {
        refreshCanvasLabels();
        return;
    }

    const labelqt::services::LabelEditResult result =
        m_labelEditController->setLabelPositions(m_currentImageIndex, visibleIndexes, visiblePositions);
    refreshCanvasLabels();
    if (result.changed) {
        selectLabelIndexes(result.selectedLabelIndexes, result.selectedLabelIndex);
    }
    else {
        selectLabelIndexes(visibleIndexes, visibleIndexes.last());
    }
}

void MainWindow::undoLastOperation()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    commitCanvasLabelTextEditor();
    commitPendingTextEdit();
    if (!m_undoStack.canUndo()) {
        updateUndoRedoActions();
        return;
    }
    showUndoRedoMessage(tr("Undo:"), m_undoStack.undo());
}

void MainWindow::redoLastOperation()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    commitCanvasLabelTextEditor();
    commitPendingTextEdit();
    if (!m_undoStack.canRedo()) {
        updateUndoRedoActions();
        return;
    }
    showUndoRedoMessage(tr("Redo:"), m_undoStack.redo());
}

void MainWindow::updateEditShortcuts()
{
    if (m_undoAction != nullptr) {
        m_undoAction->setShortcut(m_preferences.undoShortcut());
    }
    if (m_redoAction != nullptr) {
        m_redoAction->setShortcut(m_preferences.redoShortcut());
    }
}

void MainWindow::updateUndoRedoActions()
{
    updateProofreadingStatusUi();
    if (m_undoAction != nullptr) {
        m_undoAction->setEnabled(!m_automationEditingBlocked && m_undoStack.canUndo());
    }
    if (m_redoAction != nullptr) {
        m_redoAction->setEnabled(!m_automationEditingBlocked && m_undoStack.canRedo());
    }
}

void MainWindow::showUndoRedoMessage(const QString& prefix, const QString& message)
{
    if (m_operationMessageLabel == nullptr || message.isEmpty()) {
        return;
    }

    statusBar()->clearMessage();
    m_operationMessageLabel->setText(QStringLiteral("%1 %2").arg(prefix.toHtmlEscaped(), richUndoRedoMessage(message)));
    m_operationMessageLabel->setVisible(true);
    const int messageSerial = ++m_operationMessageSerial;
    QTimer::singleShot(5000, m_operationMessageLabel, [this, label = m_operationMessageLabel, messageSerial]() {
        if (label != nullptr && messageSerial == m_operationMessageSerial) {
            label->clear();
            label->setVisible(false);
        }
    });
}

QString MainWindow::richUndoRedoMessage(QString message) const
{
    QString richText = message.toHtmlEscaped();
    QStringList groups = project().groups();
    std::sort(groups.begin(), groups.end(),
              [](const QString& lhs, const QString& rhs) { return lhs.size() > rhs.size(); });

    for (const QString& group : groups) {
        const QColor color = colorForGroup(group);
        if (!color.isValid()) {
            continue;
        }

        const QString escapedGroup = group.toHtmlEscaped();
        richText.replace(escapedGroup, QStringLiteral("<span style=\"color:%1; font-weight:600;\">%2</span>")
                                           .arg(color.name(QColor::HexRgb), escapedGroup));
    }
    return richText;
}

void MainWindow::selectPreviousPage()
{
    if (m_currentImageIndex <= 0) {
        return;
    }

    selectImage(m_currentImageIndex - 1);
}

void MainWindow::selectNextPage()
{
    if (m_currentImageIndex < 0 || m_currentImageIndex >= project().images().size() - 1) {
        return;
    }

    selectImage(m_currentImageIndex + 1);
}

void MainWindow::selectNextVisibleLabel()
{
    selectNextVisibleLabelFrom(m_currentImageIndex, m_currentLabelIndex);
}

void MainWindow::selectPreviousVisibleLabel()
{
    selectPreviousVisibleLabelFrom(m_currentImageIndex, m_currentLabelIndex);
}

void MainWindow::selectNextVisibleLabelFrom(int imageIndex, int labelIndex)
{
    if (project().isEmpty() || m_groupFilterComboBox == nullptr) {
        return;
    }

    const labelqt::services::LabelNavigationTarget target = labelqt::services::LabelNavigator::nextVisibleLabel(
        project(), {imageIndex, labelIndex, m_groupFilterComboBox->selectedGroups()});
    if (target.isValid()) {
        selectLabelAndCenter(target.imageIndex, target.labelIndex);
    }
}

void MainWindow::selectPreviousVisibleLabelFrom(int imageIndex, int labelIndex)
{
    if (project().isEmpty() || m_groupFilterComboBox == nullptr) {
        return;
    }

    const labelqt::services::LabelNavigationTarget target = labelqt::services::LabelNavigator::previousVisibleLabel(
        project(), {imageIndex, labelIndex, m_groupFilterComboBox->selectedGroups()});
    if (target.isValid()) {
        selectLabelAndCenter(target.imageIndex, target.labelIndex);
    }
}

void MainWindow::selectAdjacentVisibleLabelFromShortcut(bool previous)
{
    const EditorStateController::Mode textInputMode =
        m_editorStateController == nullptr ? EditorStateController::Mode::None : m_editorStateController->activeMode();
    const int navigationImageIndex = m_currentImageIndex;
    const int navigationLabelIndex = m_currentLabelIndex;
    const bool suppressTableCommitSelection = textInputMode == EditorStateController::Mode::TableTextEditor;

    if (suppressTableCommitSelection && !project().isEmpty() && m_groupFilterComboBox != nullptr) {
        const labelqt::services::LabelNavigationTarget target =
            previous ? labelqt::services::LabelNavigator::previousVisibleLabel(
                           project(), {navigationImageIndex, navigationLabelIndex, m_groupFilterComboBox->selectedGroups()})
                     : labelqt::services::LabelNavigator::nextVisibleLabel(
                           project(), {navigationImageIndex, navigationLabelIndex, m_groupFilterComboBox->selectedGroups()});
        if (!target.isValid()) {
            commitActiveTextInput();
            return;
        }

        const auto session = m_projectController.documentSession();
        const auto& targetPage = project().images().at(target.imageIndex);
        const auto pageId = targetPage.id;
        const auto labelId = targetPage.labels.at(target.labelIndex).id();
        m_suppressedTableCommitSelectionSourceIndex = navigationLabelIndex;
        m_isTableEditorShortcutNavigation = true;
        commitActiveTextInput();
        QTimer::singleShot(0, this, [this, target, session, pageId, labelId]() {
            if (m_projectController.documentSession() != session) {
                return;
            }
            if (target.imageIndex < 0 || target.imageIndex >= project().images().size()) {
                m_suppressedTableCommitSelectionSourceIndex = -1;
                m_isTableEditorShortcutNavigation = false;
                return;
            }
            const labelqt::core::ImageEntry& image = project().images().at(target.imageIndex);
            if (image.id != pageId || target.labelIndex < 0 || target.labelIndex >= image.labels.size() ||
                image.labels.at(target.labelIndex).id() != labelId ||
                !isLabelVisibleByGroupFilter(image.labels.at(target.labelIndex))) {
                m_suppressedTableCommitSelectionSourceIndex = -1;
                m_isTableEditorShortcutNavigation = false;
                return;
            }
            selectLabelAndCenter(target.imageIndex, target.labelIndex);
            editCurrentLabelText();
            QTimer::singleShot(0, this, [this, session]() {
                if (m_projectController.documentSession() != session) {
                    return;
                }
                m_suppressedTableCommitSelectionSourceIndex = -1;
                m_isTableEditorShortcutNavigation = false;
            });
        });
        return;
    }

    if (suppressTableCommitSelection) {
        m_suppressedTableCommitSelectionSourceIndex = navigationLabelIndex;
    }
    commitActiveTextInput();
    if (previous) {
        selectPreviousVisibleLabelFrom(navigationImageIndex, navigationLabelIndex);
    }
    else {
        selectNextVisibleLabelFrom(navigationImageIndex, navigationLabelIndex);
    }
    if (m_editorStateController != nullptr) {
        m_editorStateController->restoreAfterNavigation(textInputMode,
                                                        currentImage() != nullptr && m_currentLabelIndex >= 0);
    }
    if (suppressTableCommitSelection) {
        QTimer::singleShot(0, this, [this]() { m_suppressedTableCommitSelectionSourceIndex = -1; });
    }
}

void MainWindow::editCurrentLabelText()
{
    if (isProjectEditingBlocked()) {
        return;
    }

    if (m_labelView == nullptr || m_labelModel == nullptr || currentImage() == nullptr) {
        return;
    }

    int row = m_labelView->currentIndex().row();
    if (row < 0 && m_currentLabelIndex >= 0) {
        row = m_labelModel->rowForSourceIndex(m_currentLabelIndex);
    }
    if (row < 0) {
        return;
    }

    const QModelIndex textIndex = m_labelModel->index(row, LabelTableModel::TextColumn);
    if (!textIndex.isValid()) {
        return;
    }

    m_labelView->setCurrentIndex(textIndex);
    m_labelView->edit(textIndex);
}

void MainWindow::openCanvasLabelTextEditorForCurrentLabel()
{
    if (m_canvas == nullptr || m_currentLabelIndex < 0) {
        return;
    }

    openCanvasLabelTextEditor(m_currentLabelIndex);
}

void MainWindow::revealLabel(int imageIndex, int labelIndex)
{
    const auto group = project().images().at(imageIndex).labels.at(labelIndex).group();
    auto groups = m_groupFilterComboBox->selectedGroups();
    if (!groups.contains(group)) {
        groups.append(group);
        m_groupFilterComboBox->setSelectedGroups(groups);
    }
    selectLabelAndCenter(imageIndex, labelIndex);
}

void MainWindow::selectLabelAndCenter(int imageIndex, int labelIndex)
{
    if (imageIndex < 0 || imageIndex >= project().images().size()) {
        return;
    }

    if (imageIndex != m_currentImageIndex) {
        selectImage(imageIndex);
    }

    selectLabel(labelIndex);
    if (m_imagePageViewController != nullptr) {
        m_imagePageViewController->locateLabel(labelIndex);
    }
}

QSet<QString> MainWindow::visibleGroupSet() const
{
    if (m_groupFilterComboBox == nullptr) {
        return {};
    }

    const QStringList groups = m_groupFilterComboBox->selectedGroups();
    return QSet<QString>(groups.cbegin(), groups.cend());
}

bool MainWindow::isGroupVisibleByFilter(const QString& group) const
{
    return visibleGroupSet().contains(group);
}

bool MainWindow::isLabelVisibleByGroupFilter(const labelqt::core::Label& label) const
{
    return !label.isDeleted() && isGroupVisibleByFilter(label.group());
}

QVector<int> MainWindow::selectedVisibleLabelIndexes() const
{
    const labelqt::core::ImageEntry* image = currentImage();
    const QVector<int> selectedIndexes = selectedLabelIndexes();
    if (image == nullptr || selectedIndexes.isEmpty()) {
        return {};
    }

    QVector<int> visibleIndexes;
    visibleIndexes.reserve(selectedIndexes.size());
    for (int labelIndex : selectedIndexes) {
        if (labelIndex >= 0 && labelIndex < image->labels.size() &&
            isLabelVisibleByGroupFilter(image->labels.at(labelIndex))) {
            visibleIndexes.append(labelIndex);
        }
    }
    return visibleIndexes;
}

QVector<int> MainWindow::selectedLabelIndexes() const
{
    return m_labelSelectionController == nullptr ? QVector<int>{} : m_labelSelectionController->selectedLabelIndexes();
}

void MainWindow::selectLabelIndexes(const QVector<int>& sourceIndexes, int primarySourceIndex)
{
    if (currentImage() == nullptr || m_labelSelectionController == nullptr) {
        return;
    }

    const QScopedValueRollback updatingUi(m_isUpdatingUi, true);
    m_labelSelectionController->selectIndexes(sourceIndexes, primarySourceIndex);
}

void MainWindow::refreshProjectUi()
{
    m_workspace->showProject(!project().isEmpty() || !project().filePath().isEmpty());
    if (m_searchPanel)
        m_searchPanel->invalidate();
    m_isUpdatingUi = true;
    if (m_projectViewController != nullptr) {
        m_projectViewController->refreshProject(project());
    }
    refreshGroupUi();
    m_isUpdatingUi = false;
    m_labelModel->setGroupFilter(project().groups());

    m_currentImageIndex = project().images().isEmpty() ? -1 : 0;
    refreshImageUi();
    updateWindowTitle();
    updateProofreadingStatusUi();
}

void MainWindow::detachProjectViewsFromProjectData()
{
    closeCanvasLabelTextEditor();
    m_suppressedTableCommitSelectionSourceIndex = -1;
    m_isTableEditorShortcutNavigation = false;
    if (m_imagePageViewController != nullptr) {
        m_imagePageViewController->clear();
    }
    resetPendingTextEdit();
    m_isUpdatingUi = true;
    if (m_labelView != nullptr && m_labelView->selectionModel() != nullptr) {
        m_labelView->selectionModel()->clear();
    }
    if (m_labelModel != nullptr) {
        m_labelModel->setLabelsProvider({});
    }
    if (m_canvas != nullptr) {
        m_canvas->setLabels({});
        m_canvas->setSelectedLabels({});
    }
    if (m_projectViewController != nullptr) {
        m_projectViewController->clear();
    }
    m_currentLabelIndex = -1;
    m_isUpdatingUi = false;
}

void MainWindow::replaceProjectImages(QVector<labelqt::core::ImageEntry> images, const QString& preferredImageName,
                                      int fallbackImageIndex, int zoomPercent, QPointF normalizedCenter,
                                      std::optional<QStringList> commentLines)
{
    detachProjectViewsFromProjectData();

    project().images() = std::move(images);
    if (commentLines.has_value()) {
        project().setCommentLines(std::move(*commentLines));
    }
    refreshProjectUi();

    int restoredImageIndex = project().imageIndexByName(preferredImageName);
    if (restoredImageIndex < 0 && !project().images().isEmpty()) {
        restoredImageIndex = std::clamp(fallbackImageIndex, 0, static_cast<int>(project().images().size()) - 1);
    }

    if (restoredImageIndex >= 0) {
        m_currentImageIndex = restoredImageIndex;
        refreshImageUi();
        if (m_imagePageViewController != nullptr) {
            m_imagePageViewController->restoreViewAfterCurrentImageDisplayed(zoomPercent, normalizedCenter);
        }
    }
}

void MainWindow::refreshImageUi()
{
    if (m_searchPanel)
        m_searchPanel->currentPageChanged();
    closeCanvasLabelTextEditor();
    m_isUpdatingUi = true;
    const labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr) {
        m_labelModel->setLabelsProvider({});
        m_imagePageViewController->clear();
        if (m_projectViewController != nullptr) {
            m_projectViewController->refreshCurrentPage(project(), m_currentImageIndex);
        }
        m_textEdit->clear();
        resetPendingTextEdit();
        setEditorEnabled(false);
        m_isUpdatingUi = false;
        return;
    }

    if (m_projectViewController != nullptr) {
        m_projectViewController->refreshCurrentPage(project(), m_currentImageIndex);
    }
    if (m_canvas != nullptr) {
        m_canvas->setSelectedLabels({});
    }
    m_imagePageViewController->displayCurrentImage();
    m_labelModel->setLabelsProvider([this]() -> const QVector<labelqt::core::Label>* {
        const auto* page = std::as_const(*this).currentImage();
        return page ? &page->labels : nullptr;
    });
    resizeLabelRowsToContents();
    m_textEdit->clear();
    resetPendingTextEdit();
    setEditorEnabled(false);
    m_isUpdatingUi = false;
}

QSize MainWindow::imagePreviewTargetSize() const
{
    return m_canvas == nullptr ? QSize() : m_canvas->viewport()->size();
}

void MainWindow::refreshCanvasLabels()
{
    const labelqt::core::ImageEntry* image = currentImage();
    if (image == nullptr) {
        return;
    }

    m_imagePageViewController->refreshCurrentLabels();
}

void MainWindow::refreshCurrentLabelUi()
{
    if (currentImage() == nullptr) {
        return;
    }

    refreshLabelViews();
}

void MainWindow::refreshLabelEditSelection(int imageIndex, int labelIndex)
{
    if (imageIndex != m_currentImageIndex) {
        m_currentImageIndex = imageIndex;
        refreshImageUi();
    }
    else {
        refreshCurrentLabelUi();
    }

    if (m_labelModel->rowForSourceIndex(labelIndex) >= 0) {
        selectLabel(labelIndex);
    }
    else {
        clearCurrentLabelSelection();
    }
}

void MainWindow::refreshLabelEditSelection(int imageIndex, QVector<int> labelIndexes)
{
    if (imageIndex != m_currentImageIndex) {
        m_currentImageIndex = imageIndex;
        refreshImageUi();
    }
    else {
        refreshCurrentLabelUi();
    }
    selectLabelIndexes(labelIndexes);
}

void MainWindow::clearLabelEditSelection(int imageIndex)
{
    if (imageIndex != m_currentImageIndex) {
        m_currentImageIndex = imageIndex;
        refreshImageUi();
    }
    else {
        refreshCurrentLabelUi();
    }

    clearCurrentLabelSelection();
}

void MainWindow::refreshBatch(const labelqt::core::Project& previous)
{
    const bool groupsChanged = previous.groups() != project().groups() || previous.groupIds() != project().groupIds();
    const auto* page = currentImage();
    if (!page || m_currentImageIndex >= previous.images().size()) {
        if (groupsChanged)
            refreshGroupUi();
        return;
    }
    const auto& oldLabels = previous.images().at(m_currentImageIndex).labels;
    if (!groupsChanged && oldLabels.constData() == page->labels.constData() && oldLabels.size() == page->labels.size())
        return;

    const auto selected = selectedLabelIndexes();
    const int primary = m_currentLabelIndex;
    if (groupsChanged) {
        const auto visible = m_groupFilterComboBox->selectedGroups();
        const bool all = m_groupFilterComboBox->isAllSelected();
        const auto remap = [&](const QString& name) { return project().groupName(previous.groupId(name)); };
        const auto insert = remap(m_insertGroupComboBox->currentText());
        QStringList filter;
        for (const auto& name : visible) {
            const auto mapped = remap(name);
            if (!mapped.isEmpty())
                filter.append(mapped);
        }
        refreshGroupUi();
        const QScopedValueRollback updating(m_isUpdatingUi, true);
        if (!insert.isEmpty())
            m_insertGroupComboBox->setCurrentText(insert);
        if (!all)
            m_groupFilterComboBox->setSelectedGroups(filter);
        m_labelModel->setGroupFilter(m_groupFilterComboBox->selectedGroups());
        m_canvas->setVisibleGroups(m_groupFilterComboBox->selectedGroups());
        resizeLabelRowsToContents();
        refreshCanvasLabels();
    }
    else {
        refreshLabelViews();
    }
    const QScopedValueRollback updating(m_isUpdatingUi, true);
    m_labelSelectionController->restoreAfterBatch(oldLabels, page->labels, selected, primary);
}

void MainWindow::refreshGroupUi()
{
    m_isUpdatingUi = true;
    const QString previousInsertGroup = m_insertGroupComboBox->currentText();
    m_labelGroupComboBox->clear();
    m_insertGroupComboBox->clear();
    if (project().groups().isEmpty()) {
        project().setGroups(defaultProjectGroups());
    }
    m_groupFilterComboBox->setGroups(project().groups(), m_preferences.groupStyles());
    m_canvas->setGroups(project().groups());
    m_canvas->setVisibleGroups(m_groupFilterComboBox->selectedGroups());
    m_labelGroupComboBox->addItems(project().groups());
    m_insertGroupComboBox->addItems(project().groups());
    if (!previousInsertGroup.isEmpty()) {
        m_insertGroupComboBox->setCurrentText(previousInsertGroup);
    }
    refreshGroupStyles();
    m_isUpdatingUi = false;
}

void MainWindow::refreshGroupStyles()
{
    m_labelModel->setGroups(project().groups(), m_preferences.groupStyles());
    m_labelGroupDelegate->setGroups(project().groups(), m_preferences.groupStyles());
    applyGroupStylesToCombo(m_insertGroupComboBox);
    updateInsertGroupTextColor();
}

void MainWindow::resizeLabelRowsToContents()
{
    if (m_labelView == nullptr) {
        return;
    }

    m_labelView->resizeRowsToContents();
    for (int row = 0; row < m_labelModel->rowCount(); ++row) {
        capLabelRowHeight(row);
    }
}

void MainWindow::capLabelRowHeight(int row)
{
    if (m_labelView == nullptr || row < 0 || row >= m_labelModel->rowCount()) {
        return;
    }

    const QFontMetrics metrics(m_labelView->font());
    const int contentHeight = metrics.lineSpacing() * std::max(1, m_labelTableMaxTextRows);
    const int verticalMargin = 10;
    const int maximumHeight =
        std::max(m_labelView->verticalHeader()->minimumSectionSize(), contentHeight + verticalMargin);
    if (m_labelView->rowHeight(row) > maximumHeight) {
        m_labelView->setRowHeight(row, maximumHeight);
    }
}

void MainWindow::focusLabelTableSelection()
{
    if (m_labelView != nullptr && m_labelView->isEnabled()) {
        m_labelView->setFocus(Qt::OtherFocusReason);
    }
}

void MainWindow::restoreLayoutState()
{
    const labelqt::services::WindowLayoutState state = m_sessionStateStore.loadWindowLayout();

    if (!state.geometry.isEmpty()) {
        restoreGeometry(state.geometry);
    }

    if (!state.windowState.isEmpty()) {
        restoreState(state.windowState);
    }

    if (!state.rootSplitterState.isEmpty() && m_rootSplitter != nullptr) {
        m_rootSplitter->restoreState(state.rootSplitterState);
    }

    if (!state.rightSplitterState.isEmpty() && m_rightSplitter != nullptr) {
        m_rightSplitter->restoreState(state.rightSplitterState);
    }
}

void MainWindow::saveLayoutState() const
{
    labelqt::services::WindowLayoutState state;
    state.geometry = saveGeometry();
    state.windowState = saveState();
    if (m_rootSplitter != nullptr) {
        state.rootSplitterState = m_rootSplitter->saveState();
    }
    if (m_rightSplitter != nullptr) {
        state.rightSplitterState = m_rightSplitter->saveState();
    }
    m_sessionStateStore.saveWindowLayout(state);
}

void MainWindow::restoreLabelTableColumnWidths()
{
    if (m_labelView == nullptr || m_labelView->horizontalHeader() == nullptr) {
        return;
    }

    QHeaderView* header = m_labelView->horizontalHeader();
    const QSignalBlocker blocker(header);
    header->resizeSection(LabelTableModel::NumberColumn,
                          std::max(minimumLabelNumberColumnWidth,
                                   m_sessionStateStore.labelTableNumberColumnWidth(defaultLabelNumberColumnWidth)));
    header->resizeSection(LabelTableModel::GroupColumn,
                          std::max(minimumLabelGroupColumnWidth,
                                   m_sessionStateStore.labelTableGroupColumnWidth(defaultLabelGroupColumnWidth)));
}

void MainWindow::saveLabelTableColumnWidths() const
{
    if (m_labelView != nullptr && m_labelView->horizontalHeader() != nullptr) {
        m_sessionStateStore.saveLabelTableColumnWidths(m_labelView->columnWidth(LabelTableModel::NumberColumn),
                                                       m_labelView->columnWidth(LabelTableModel::GroupColumn));
    }
}

void MainWindow::restoreProjectSessionState()
{
    if (project().isEmpty() || project().filePath().isEmpty() || project().images().isEmpty()) {
        return;
    }

    const labelqt::services::ProjectSessionState state = m_sessionStateStore.loadProjectSession(project().filePath());
    if (!state.isValid) {
        return;
    }

    const int imageIndex = state.resolveImageIndex(project());

    m_currentImageIndex = imageIndex;
    m_currentLabelIndex = -1;
    refreshImageUi();
    if (m_imagePageViewController != nullptr) {
        m_imagePageViewController->restoreViewAfterCurrentImageDisplayed(state.zoomPercent, state.viewCenter);
    }

    const labelqt::core::ImageEntry* image = currentImage();
    QVector<int> selectedLabelIndexes;
    selectedLabelIndexes.reserve(state.selectedLabelIndexes.size());
    for (int labelIndex : state.resolveLabelIndexes(project())) {
        if (image != nullptr && labelIndex >= 0 && labelIndex < image->labels.size() &&
            !image->labels.at(labelIndex).isDeleted() && m_labelModel->rowForSourceIndex(labelIndex) >= 0) {
            selectedLabelIndexes.append(labelIndex);
        }
    }
    if (!selectedLabelIndexes.isEmpty()) {
        const int primary = state.resolvePrimaryLabelIndex(project());
        const int primaryLabelIndex = selectedLabelIndexes.contains(primary) ? primary : selectedLabelIndexes.last();
        selectLabelIndexes(selectedLabelIndexes, primaryLabelIndex);
    }
}

void MainWindow::saveProjectSessionState() const
{
    if (project().isEmpty() || project().filePath().isEmpty() || m_currentImageIndex < 0 ||
        m_currentImageIndex >= project().images().size() || m_canvas == nullptr) {
        return;
    }

    labelqt::services::ProjectSessionState state;
    state.isValid = true;
    state.imageIndex = m_currentImageIndex;
    state.imageName = project().images().at(m_currentImageIndex).name;
    state.imageId = project().images().at(m_currentImageIndex).id;
    state.zoomPercent = m_canvas->zoomPercent();
    state.viewCenter = m_canvas->normalizedViewCenter();
    state.selectedLabelIndex = m_currentLabelIndex;
    state.selectedLabelIndexes = selectedLabelIndexes();
    const auto& labels = project().images().at(m_currentImageIndex).labels;
    for (int index : state.selectedLabelIndexes) {
        if (index >= 0 && index < labels.size())
            state.selectedLabelIds.append(labels.at(index).id());
    }
    if (m_currentLabelIndex >= 0 && m_currentLabelIndex < labels.size())
        state.selectedLabelId = labels.at(m_currentLabelIndex).id();
    m_sessionStateStore.saveProjectSession(project().filePath(), state);
}

void MainWindow::configureBackupTimer()
{
    if (m_backupTimer == nullptr) {
        return;
    }

    m_backupTimer->start(m_preferences.backupIntervalSeconds() * 1000);
}

void MainWindow::performAutoBackup()
{
    const labelqt::services::AutoBackupResult result = m_projectController.performAutoBackup(m_preferences);
    switch (result.status) {
    case labelqt::services::AutoBackupResult::Status::Skipped:
        return;
    case labelqt::services::AutoBackupResult::Status::Saved:
        statusBar()->showMessage(tr("Auto backed up %1").arg(result.path), 4000);
        return;
    case labelqt::services::AutoBackupResult::Status::Failed:
        if (QFileInfo(result.error).isAbsolute()) {
            statusBar()->showMessage(tr("Auto backup failed: could not create %1").arg(result.error), 4000);
        }
        else {
            statusBar()->showMessage(tr("Auto backup failed: %1").arg(result.error), 4000);
        }
        return;
    }
}

void MainWindow::applyLabelTableFont()
{
    if (m_labelView == nullptr) {
        return;
    }

    QFont font = m_defaultLabelTableFont;
    if (!m_preferences.labelTableFontFamily().isEmpty()) {
        font.setFamily(m_preferences.labelTableFontFamily());
    }
    if (m_preferences.labelTableFontPointSize() > 0.0) {
        font.setPointSizeF(m_preferences.labelTableFontPointSize());
    }

    font = labelqt::ui::withSymbolFont(font);
    m_labelView->setFont(font);
    m_labelView->viewport()->setFont(font);
    resizeLabelRowsToContents();
}

void MainWindow::applyTextEditorFont()
{
    if (m_textEdit == nullptr) {
        return;
    }

    QFont font = m_defaultTextEditFont;
    if (!m_preferences.labelTextEditorFontFamily().isEmpty()) {
        font.setFamily(m_preferences.labelTextEditorFontFamily());
    }
    if (m_preferences.labelTextEditorFontPointSize() > 0.0) {
        font.setPointSizeF(m_preferences.labelTextEditorFontPointSize());
    }
    m_textEdit->setFont(labelqt::ui::withSymbolFont(font));
}

void MainWindow::showPreferenceWarnings()
{
    if (m_warningLabel == nullptr) {
        return;
    }

    if (m_preferenceWarnings.isEmpty()) {
        m_warningLabel->clear();
        m_warningLabel->setToolTip({});
        m_warningLabel->setVisible(false);
        return;
    }

    QStringList messages;
    messages.reserve(m_preferenceWarnings.size());
    for (const labelqt::core::AppPreferenceWarning& warning : m_preferenceWarnings) {
        messages.append(preferenceWarningText(warning));
    }

    m_warningLabel->setText(tr("Preference warnings"));
    m_warningLabel->setToolTip(messages.join(QStringLiteral("\n")));
    m_warningLabel->setVisible(true);
}

void MainWindow::applyPreferences(labelqt::core::AppPreferencesLoadResult result)
{
    const bool languageChanged = m_preferences.applicationLanguage() != result.preferences.applicationLanguage();
    m_preferences = result.preferences;
    m_bottomSymbols->setPreferences(m_preferences);
    m_tableSymbols->setPreferences(m_preferences);
    if (m_searchPanel)
        m_searchPanel->setPreferences(m_preferences);
    if (m_imageReview)
        m_imageReview->applyShortcuts(m_preferences);
    m_preferenceWarnings = std::move(result.warnings);
    labelqt::services::TextDiffService::setCleanupMode(m_preferences.textDiffCleanupMode());
    m_labelTableMaxTextRows = m_preferences.labelTableMaxTextRows();
    m_labelTextDelegate->setCommitShortcut(m_preferences.commitLabelTextShortcut());
    m_labelTextDelegate->setMaximumTextRows(m_labelTableMaxTextRows);
    if (m_shortcutController != nullptr) {
        m_shortcutController->setPreferences(m_preferences);
    }
    if (m_automationShortcutController != nullptr) {
        m_automationShortcutController->setPreferences(m_preferences);
    }
    if (m_automationController != nullptr) {
        m_automationController->setPreferences(m_preferences);
    }
    if (m_canvasTextEditController != nullptr) {
        m_canvasTextEditController->setPreferences(m_preferences);
    }

    if (m_canvas != nullptr) {
        m_canvas->setPreferences(m_preferences);
    }

    // Preferences change presentation, not the project groups or label indexes.
    m_groupFilterComboBox->setGroupStyles(m_preferences.groupStyles());
    refreshGroupStyles();
    applyLabelTableFont();
    applyTextEditorFont();
    updateEditShortcuts();
    configureBackupTimer();
    showPreferenceWarnings();
    if (languageChanged) {
        showMainWindowInformation(this, tr("Language Changed"),
                                  tr("The language change will take effect after restarting the application."));
    }
    statusBar()->showMessage(tr("Preferences applied"), 4000);
}

QString MainWindow::preferenceWarningText(const labelqt::core::AppPreferenceWarning& warning) const
{
    using labelqt::core::AppPreferenceWarningType;

    switch (warning.type) {
    case AppPreferenceWarningType::FileNotReadable:
        return tr("Could not read preference.json; using default preferences.");
    case AppPreferenceWarningType::InvalidJson:
        return tr("preference.json is not valid JSON: %1; using default preferences.").arg(warning.detail);
    case AppPreferenceWarningType::RootNotObject:
        return tr("preference.json must contain a JSON object; using default preferences.");
    case AppPreferenceWarningType::AppearanceNotObject:
        return tr("appearance must be a JSON object; using default appearance preferences.");
    case AppPreferenceWarningType::AppearanceStyleWrongType:
        return tr("%1 must be a string; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::AppearanceLanguageWrongType:
        return tr("%1 must be a string; using the system language.").arg(warning.key);
    case AppPreferenceWarningType::ProofreadingNotObject:
        return tr("proofreading must be a JSON object; using default proofreading preferences.");
    case AppPreferenceWarningType::TextDiffCleanupModeInvalid:
        return tr("%1 must be auto, semantic, or raw; using automatic text diff cleanup.").arg(warning.key);
    case AppPreferenceWarningType::AutomationNotObject:
        return tr("automation must be a JSON object; using default automation preferences.");
    case AppPreferenceWarningType::AutomationShowRunLogWrongType:
        return tr("%1 must be true or false; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonNotObject:
        return tr("%1 must be a JSON object; using default Python automation settings.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonCommandWrongType:
        return tr("%1 must be a string; using automatic Python detection.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonArgumentsNotArray:
        return tr("%1 must be an array; ignoring Python arguments.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonArgumentWrongType:
        return tr("%1 entry %2 must be a string; ignoring this Python argument.")
            .arg(warning.key)
            .arg(warning.index + 1);
    case AppPreferenceWarningType::AutomationPythonAutoInstallRequirementsWrongType:
        return tr("%1 must be true or false; requirements will not be installed automatically.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonPipIndexUrlWrongType:
        return tr("%1 must be a string; using the pip default index.").arg(warning.key);
    case AppPreferenceWarningType::AutomationShortcutsNotObject:
        return tr("%1 must be a JSON object; ignoring automation shortcuts.").arg(warning.key);
    case AppPreferenceWarningType::AutomationShortcutInvalid:
        return tr("%1 must be a valid shortcut string; ignoring this automation shortcut.").arg(warning.key);
    case AppPreferenceWarningType::SpecialSymbolInvalid:
        return tr("Invalid special symbol data: %1.").arg(warning.key);
    case AppPreferenceWarningType::SymbolShortcutInvalid:
        return tr("Invalid or conflicting symbol shortcut disabled: %1.").arg(warning.key);
    case AppPreferenceWarningType::LabelMarkerNotObject:
        return tr("labelMarker must be a JSON object; using default marker preferences.");
    case AppPreferenceWarningType::MarkerSizeWrongType:
        return tr("%1 must be a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::MarkerSizeOutOfRange:
        return tr("%1 must be a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTableNotObject:
        return tr("labelTable must be a JSON object; using default label table preferences.");
    case AppPreferenceWarningType::LabelTableMaxTextRowsWrongType:
        return tr("%1 must be a positive integer; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTableMaxTextRowsOutOfRange:
        return tr("%1 must be a positive integer; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTableFontFamilyWrongType:
        return tr("%1 must be a string; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTableFontPointSizeWrongType:
        return tr("%1 must be zero or a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTableFontPointSizeOutOfRange:
        return tr("%1 must be zero or a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTextEditorNotObject:
        return tr("labelTextEditor must be a JSON object; using default text editor preferences.");
    case AppPreferenceWarningType::LabelTextEditorFontFamilyWrongType:
        return tr("%1 must be a string; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTextEditorFontPointSizeWrongType:
        return tr("%1 must be zero or a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTextEditorFontPointSizeOutOfRange:
        return tr("%1 must be zero or a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::MarkerTextBubbleNotObject:
        return tr("markerTextBubble must be a JSON object; using default marker text bubble preferences.");
    case AppPreferenceWarningType::MarkerTextBubbleFontFamilyWrongType:
        return tr("%1 must be a string; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::MarkerTextBubbleFontPointSizeWrongType:
        return tr("%1 must be zero or a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::MarkerTextBubbleFontPointSizeOutOfRange:
        return tr("%1 must be zero or a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::MarkerTextBubbleOpacityWrongType:
        return tr("%1 must be a number between 0 and 1; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::MarkerTextBubbleOpacityOutOfRange:
        return tr("%1 must be a number between 0 and 1; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::MarkerTextBubbleMaxLineCharactersWrongType:
    case AppPreferenceWarningType::MarkerTextBubbleMaxLineCharactersOutOfRange:
        return tr("%1 must be a positive integer; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::CanvasLabelTextEditorNotObject:
        return tr("canvasLabelTextEditor must be a JSON object; using default canvas label editor preferences.");
    case AppPreferenceWarningType::CanvasLabelTextEditorOpacityWrongType:
        return tr("%1 must be a number between 0 and 1; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::CanvasLabelTextEditorOpacityOutOfRange:
        return tr("%1 must be a number between 0 and 1; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::GroupStylesNotArray:
        return tr("groupStyles must be an array; group styles will use defaults.");
    case AppPreferenceWarningType::GroupStyleNotObject:
        return tr("groupStyles[%1] must be a JSON object; this group style will use defaults.").arg(warning.index);
    case AppPreferenceWarningType::InvalidGroupStyleColor:
        return tr("groupStyles[%1].groupColor is not a valid color; this color was skipped.").arg(warning.index);
    case AppPreferenceWarningType::GroupStyleMarkerSizeWrongType:
        return tr("%1 must be a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::GroupStyleMarkerSizeOutOfRange:
        return tr("%1 must be a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::GroupStyleMarkerStyleInvalid:
        return tr("groupStyles[%1].markerStyle must be circle or square; using the default value.").arg(warning.index);
    case AppPreferenceWarningType::InputNotObject:
        return tr("input must be a JSON object; using default input preferences.");
    case AppPreferenceWarningType::MoveLabelModifierInvalid:
    case AppPreferenceWarningType::PreviousLabelModifierInvalid:
        return tr("%1 must be a modifier name or modifier combination; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::ImageReviewShortcutConflict:
        return tr("Conflicting image review shortcut disabled: %1").arg(warning.key);
    case AppPreferenceWarningType::UndoShortcutInvalid:
    case AppPreferenceWarningType::RedoShortcutInvalid:
    case AppPreferenceWarningType::NextLabelShortcutInvalid:
    case AppPreferenceWarningType::AlternatePreviousLabelShortcutInvalid:
    case AppPreferenceWarningType::AlternateNextLabelShortcutInvalid:
    case AppPreferenceWarningType::PreviousPageShortcutInvalid:
    case AppPreferenceWarningType::NextPageShortcutInvalid:
    case AppPreferenceWarningType::EditLabelTextShortcutInvalid:
    case AppPreferenceWarningType::CommitLabelTextShortcutInvalid:
    case AppPreferenceWarningType::DeleteLabelShortcutInvalid:
    case AppPreferenceWarningType::FindProjectShortcutInvalid:
    case AppPreferenceWarningType::NextSearchMatchShortcutInvalid:
    case AppPreferenceWarningType::PreviousSearchMatchShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewSaveIssueShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewNextCategoryShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewMarkShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewPreviousPageShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewNextPageShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewHoldShortcutInvalid:
        return tr("%1 must be a valid key sequence; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::BackupPathWrongType:
        return tr("%1 must be a non-empty string; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::BackupIntervalWrongType:
        return tr("%1 must be a positive integer; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::BackupIntervalOutOfRange:
        return tr("%1 must be a positive integer; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::BackupRetentionInvalid:
        return tr("%1 must be an integer from 0 to 10000; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::SearchShortcutConflict:
        return tr("Conflicting search shortcut disabled: %1").arg(warning.key);
    }

    return tr("Unknown preference warning.");
}

QStringList MainWindow::defaultProjectGroups() const
{
    return labelqt::services::ProjectCreationService::defaultGroups();
}

bool MainWindow::isProofreadingModeActive() const
{
    return m_proofreadingController != nullptr && m_proofreadingController->isActive();
}

bool MainWindow::shouldCenterCanvasForTableSelection() const
{
    return isProofreadingModeActive() && m_labelSelectionController != nullptr &&
           m_labelSelectionController->isTableUserSelectionChange() && m_canvas != nullptr;
}

void MainWindow::markDirty()
{
    if (!m_isUpdatingUi) {
        m_projectController.markDirty();
        if (m_searchPanel)
            m_searchPanel->invalidate();
        updateWindowTitle();
    }
}

void MainWindow::setDirty(bool dirty)
{
    if (m_projectController.isDirty() == dirty) {
        return;
    }

    m_projectController.setDirty(dirty);
    updateWindowTitle();
}

void MainWindow::updateProofreadingStatusUi()
{
    if (m_proofreadingController != nullptr) m_proofreadingController->updateUi(m_automationEditingBlocked);
}

bool MainWindow::promptToSaveIfDirty()
{
    commitActiveTextInput();
    if (!m_projectController.isDirty()) {
        return true;
    }

    const QMessageBox::StandardButton result =
        showMainWindowMessageBox(this, QMessageBox::Warning, tr("Unsaved changes"),
                                 tr("The current project has unsaved changes. Do you want to save them?"),
                                 QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Save);

    const labelqt::services::SaveChangesChoice choice =
        result == QMessageBox::Save      ? labelqt::services::SaveChangesChoice::Save
        : result == QMessageBox::Discard ? labelqt::services::SaveChangesChoice::Discard
                                         : labelqt::services::SaveChangesChoice::Cancel;
    const labelqt::services::SaveChangesAction action =
        labelqt::services::SaveChangesDecision::actionForChoice(choice);
    if (action == labelqt::services::SaveChangesAction::SaveThenContinue) {
        return saveProject();
    }

    return action == labelqt::services::SaveChangesAction::ContinueWithoutSaving;
}

void MainWindow::updateWindowTitle()
{
    QString title = QStringLiteral("LabelQt");
    if (!project().filePath().isEmpty()) {
        title += QStringLiteral(" - %1").arg(project().filePath());
    }
    if (m_projectController.isDirty()) {
        title += QStringLiteral(" *");
    }
    setWindowTitle(title);
}

void MainWindow::updateRecentProjectsMenu()
{
    if (m_recentProjectsMenu == nullptr) {
        return;
    }

    m_recentProjectsMenu->setEnabled(!m_automationEditingBlocked);
    m_recentProjectsMenu->clear();
    const QStringList paths = m_sessionStateStore.recentProjectPaths();
    if (m_workspace)
        m_workspace->setRecentProjects(paths);
    if (paths.isEmpty()) {
        QAction* emptyAction = m_recentProjectsMenu->addAction(tr("No recent projects"));
        emptyAction->setEnabled(false);
        return;
    }

    for (const QString& path : paths) {
        const QFileInfo fileInfo(path);
        QAction* action = m_recentProjectsMenu->addAction(path);
        action->setData(path);
        action->setToolTip(path);
        if (!fileInfo.exists()) {
            action->setText(tr("%1 (missing)").arg(action->text()));
        }
        connect(action, &QAction::triggered, this, [this, path] { requestOpenRecent(path); });
    }
}

void MainWindow::applyGroupStylesToCombo(QComboBox* comboBox)
{
    for (int i = 0; i < comboBox->count(); ++i) {
        const QColor color = colorForGroup(comboBox->itemText(i));
        comboBox->setItemData(i, color.isValid() ? QVariant(color) : QVariant(), Qt::ForegroundRole);
    }
}

void MainWindow::updateInsertGroupTextColor()
{
    const QColor color = colorForGroup(m_insertGroupComboBox->currentText());
    // Updating the active group should not repolish the combo or its popup.
    QPalette palette;
    if (color.isValid()) {
        for (auto state : {QPalette::Active, QPalette::Inactive}) {
            palette.setColor(state, QPalette::Text, color);
            palette.setColor(state, QPalette::ButtonText, color);
        }
    }
    m_insertGroupComboBox->setPalette(palette);
}

QColor MainWindow::colorForGroup(const QString& group) const
{
    const int index = static_cast<int>(project().groups().indexOf(group));
    if (index < 0 || index >= static_cast<int>(m_preferences.groupStyles().size())) {
        return {};
    }
    return m_preferences.groupStyles().at(index).groupColor;
}

int MainWindow::labelCountForGroup(const QString& group) const
{
    return project().activeLabelCountForGroup(group);
}

void MainWindow::setEditorEnabled(bool enabled)
{
    m_textEdit->setEnabled(enabled);
    m_bottomSymbols->button()->setVisible(enabled);
    m_labelGroupComboBox->setEnabled(enabled);
}

void MainWindow::setAutomationEditingBlocked(bool running)
{
    m_automationEditingBlocked = running;

    const bool hasProject = !project().isEmpty();
    const bool hasPreviousPage = m_currentImageIndex > 0;
    const bool hasNextPage = m_currentImageIndex >= 0 && m_currentImageIndex < project().images().size() - 1;

    setEditorEnabled(!running && hasProject && m_currentLabelIndex >= 0);
    if (m_canvas != nullptr) {
        m_canvas->setReadOnly(running);
        m_canvas->setEnabled(hasProject);
    }
    if (m_labelView != nullptr) {
        m_labelView->setEnabled(!running);
    }
    if (m_insertGroupComboBox != nullptr) {
        m_insertGroupComboBox->setEnabled(!running && hasProject);
    }
    if (m_groupFilterComboBox != nullptr) {
        m_groupFilterComboBox->setEnabled(hasProject);
    }
    if (m_imageComboBox != nullptr) {
        m_imageComboBox->setEnabled(hasProject);
    }
    if (m_previousButton != nullptr) {
        m_previousButton->setEnabled(hasProject && hasPreviousPage);
    }
    if (m_nextButton != nullptr) {
        m_nextButton->setEnabled(hasProject && hasNextPage);
    }
    if (m_labelModeButton != nullptr) {
        m_labelModeButton->setEnabled(hasProject);
    }
    if (m_selectionModeButton != nullptr) {
        m_selectionModeButton->setEnabled(hasProject);
    }
    if (m_undoAction != nullptr) {
        m_undoAction->setEnabled(!running && m_undoStack.canUndo());
    }
    if (m_redoAction != nullptr) {
        m_redoAction->setEnabled(!running && m_undoStack.canRedo());
    }
    if (m_newProjectAction != nullptr) {
        m_newProjectAction->setEnabled(!running);
    }
    if (m_openProjectAction != nullptr) {
        m_openProjectAction->setEnabled(!running);
    }
    if (m_recentProjectsMenu != nullptr) {
        m_recentProjectsMenu->setEnabled(!running);
    }
    if (m_mergeProjectsAction != nullptr) {
        m_mergeProjectsAction->setEnabled(!running);
    }
    if (m_reorderPagesAction != nullptr) {
        m_reorderPagesAction->setEnabled(!running && hasProject);
    }
    if (m_saveProjectAction != nullptr) {
        m_saveProjectAction->setEnabled(!running && hasProject);
    }
    if (m_saveProjectAsAction != nullptr) {
        m_saveProjectAsAction->setEnabled(!running && hasProject);
    }
    updateProofreadingStatusUi();
}

bool MainWindow::isProjectEditingBlocked() const noexcept
{
    return m_automationEditingBlocked;
}

labelqt::core::Project& MainWindow::project() noexcept
{
    return m_projectController.project();
}

const labelqt::core::Project& MainWindow::project() const noexcept
{
    return m_projectController.project();
}

labelqt::core::ImageEntry* MainWindow::currentImage()
{
    if (m_currentImageIndex < 0 || m_currentImageIndex >= project().images().size()) {
        return nullptr;
    }
    return &project().images()[m_currentImageIndex];
}

const labelqt::core::ImageEntry* MainWindow::currentImage() const
{
    if (m_currentImageIndex < 0 || m_currentImageIndex >= project().images().size()) {
        return nullptr;
    }
    return &project().images().at(m_currentImageIndex);
}
