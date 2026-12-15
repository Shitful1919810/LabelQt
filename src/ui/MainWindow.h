#pragma once

#include "core/AppPreferences.h"
#include "core/UndoStack.h"
#include "services/automation/AutomationService.h"
#include "services/io/ImagePageCache.h"
#include "services/label/LabelEditController.h"
#include "services/project/ProjectController.h"
#include "services/project/ProjectWorkflowController.h"
#include "services/project/SessionStateStore.h"
#include "ui/widgets/GroupFilterComboBox.h"
#include "ui/canvas/ImageCanvas.h"
#include "ui/labeltable/LabelTableModel.h"

#include <QColor>
#include <QFont>
#include <QMainWindow>
#include <QPersistentModelIndex>
#include <QPointF>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QVariant>
#include <QVector>

#include <memory>
#include <optional>

class QCloseEvent;
class QAction;
class QComboBox;
class QLabel;
class QMenu;
class QPlainTextEdit;
class QPushButton;
class QSplitter;
class WorkspaceShell;
class QTableView;
class QTimer;
class QToolButton;
class AutomationController;
class AutomationShortcutController;
class CanvasLabelTextEditController;
class SpecialSymbolController;
class EditorStateController;
class LabelGroupDelegate;
class LabelSelectionController;
class LabelTableView;
class LabelTextDelegate;
class ImagePageViewController;
class ImageReviewWindow;
class MainWindowShortcutController;
class PageSelectorComboBox;
class ProjectViewController;
class ProjectRecoveryController;
class ProjectExternalChangeController;
class ProjectSearchPanel;
class ProofreadingController;
class ProofreadNotesWidget;
class PreferenceDialog;
class ViewportFittedTableColumns;

namespace labelqt::services {
struct ClipboardLabels;
struct ProjectImageRenamePlan;
}

class MainWindow final : public QMainWindow {
    Q_OBJECT

public:
    explicit MainWindow(QWidget* parent = nullptr);
    ~MainWindow() override;

    bool openProjectFile(const QString& path);
    bool openMostRecentProject();

protected:
    void closeEvent(QCloseEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    void createActions();
    void createMenus();
    void createCentralWidget();
    void newProject();
    void openProject();
    void mergeProjects();
    void reorderPages();
    bool executeImageRenamePlan(const labelqt::services::ProjectImageRenamePlan& plan);
    void startProofreadingBaseline();
    void showProofreadingChanges();
    void compareWithProject();
    void showImageReview();
    void showAutomationDiscoveryWarnings(const QStringList& warnings);
    QString chooseProjectFile();
    QString resolveRecentPath(const QString& path);
    void requestOpenRecent(const QString& path);
    void showSelectionMenu(const QPoint& globalPosition, bool groupsOnly = false);
    void openPreferences();
    bool saveProject();
    bool saveProjectAs();
    void addGroup();
    void removeGroup();
    void updateGroupFilter(const QStringList& groups);
    void selectImage(int index);
    void selectLabel(int index);
    void selectLabelFromCanvas(int index, Qt::KeyboardModifiers modifiers);
    void selectLabelFromCanvasHover(int index);
    void addLabel(QPointF normalizedPosition);
    labelqt::services::ClipboardLabels selectedVisibleClipboardLabels() const;
    void copyToClipboard();
    void copySelectedLabelsToClipboard();
    void cutSelectedLabelsToClipboard();
    void pasteLabelsFromClipboard();
    void deleteSingleLabelFromCanvas(int index);
    void deleteSelectedLabels();
    void changeSelectedLabelsGroup(const QString& group);
    void showLabelContextMenu(const QPoint& position);
    void reorderLabels(QVector<int> sourceIndexes, int visibleDropRow);
    void updateCurrentLabelText();
    bool updateCurrentLabelDetails(int index);
    void commitActiveTextInput();
    void commitPendingTextEdit();
    void resetPendingTextEdit();
    void refreshLabelTableView();
    void refreshLabelViews();
    void clearCurrentLabelSelection();
    void updateCurrentLabelGroup(int index);
    void updateLabelFromTable(int sourceIndex, int column, QVariant newValue);
    void previewLabelTextFromTableEditor(QPersistentModelIndex index, const QString& text);
    void clearLabelTextPreviewFromTableEditor(QPersistentModelIndex index);
    void openCanvasLabelTextEditor(int index);
    void commitCanvasLabelTextEditor();
    void cancelCanvasLabelTextEditor();
    void closeCanvasLabelTextEditor();
    void moveLabel(int index, QPointF normalizedPosition);
    void moveLabels(QVector<int> indexes, QVector<QPointF> normalizedPositions);
    void undoLastOperation();
    void redoLastOperation();
    void updateEditShortcuts();
    void updateUndoRedoActions();
    void showUndoRedoMessage(const QString& prefix, const QString& message);
    QString richUndoRedoMessage(QString message) const;
    void selectPreviousPage();
    void selectNextPage();
    void selectNextVisibleLabel();
    void selectPreviousVisibleLabel();
    void selectNextVisibleLabelFrom(int imageIndex, int labelIndex);
    void selectPreviousVisibleLabelFrom(int imageIndex, int labelIndex);
    void selectAdjacentVisibleLabelFromShortcut(bool previous);
    void editCurrentLabelText();
    void openCanvasLabelTextEditorForCurrentLabel();
    void selectLabelAndCenter(int imageIndex, int labelIndex);
    void revealLabel(int imageIndex, int labelIndex);
    QSet<QString> visibleGroupSet() const;
    bool isGroupVisibleByFilter(const QString& group) const;
    bool isLabelVisibleByGroupFilter(const labelqt::core::Label& label) const;
    QVector<int> selectedVisibleLabelIndexes() const;
    QVector<int> selectedLabelIndexes() const;
    void selectLabelIndexes(const QVector<int>& sourceIndexes, int primarySourceIndex = -1);
    void refreshProjectUi();
    void detachProjectViewsFromProjectData();
    void replaceProjectImages(QVector<labelqt::core::ImageEntry> images, const QString& preferredImageName,
                              int fallbackImageIndex, int zoomPercent, QPointF normalizedCenter,
                              std::optional<QStringList> commentLines = std::nullopt);
    void refreshImageUi();
    QSize imagePreviewTargetSize() const;
    void refreshCanvasLabels();
    void refreshCurrentLabelUi();
    void refreshLabelEditSelection(int imageIndex, int labelIndex);
    void refreshLabelEditSelection(int imageIndex, QVector<int> labelIndexes);
    void clearLabelEditSelection(int imageIndex);
    void refreshGroupUi();
    void refreshGroupStyles();
    void refreshBatch(const labelqt::core::Project& previous);
    void resizeLabelRowsToContents();
    void capLabelRowHeight(int row);
    void focusLabelTableSelection();
    void restoreLayoutState();
    void saveLayoutState() const;
    void restoreLabelTableColumnWidths();
    void saveLabelTableColumnWidths() const;
    void restoreProjectSessionState();
    void saveProjectSessionState() const;
    void configureBackupTimer();
    void performAutoBackup();
    void applyLabelTableFont();
    void applyTextEditorFont();
    void showPreferenceWarnings();
    void applyPreferences(labelqt::core::AppPreferencesLoadResult result);
    QString preferenceWarningText(const labelqt::core::AppPreferenceWarning& warning) const;
    QStringList defaultProjectGroups() const;
    bool isProofreadingModeActive() const;
    bool shouldCenterCanvasForTableSelection() const;
    void markDirty();
    void setDirty(bool dirty);
    bool promptToSaveIfDirty();
    void updateWindowTitle();
    void updateProofreadingStatusUi();
    bool loadProjectFile(const QString& path, bool showErrors, const QString& successMessage,
                         std::optional<labelqt::services::FileRevision> expectedRevision = {});
    void updateRecentProjectsMenu();
    void applyGroupStylesToCombo(QComboBox* comboBox);
    void updateInsertGroupTextColor();
    QColor colorForGroup(const QString& group) const;
    int labelCountForGroup(const QString& group) const;
    void setEditorEnabled(bool enabled);
    void setAutomationEditingBlocked(bool running);
    bool isProjectEditingBlocked() const noexcept;
    labelqt::core::Project& project() noexcept;
    const labelqt::core::Project& project() const noexcept;
    labelqt::core::ImageEntry* currentImage();
    const labelqt::core::ImageEntry* currentImage() const;

    ImageCanvas* m_canvas{nullptr};
    LabelTableModel* m_labelModel{nullptr};
    LabelTextDelegate* m_labelTextDelegate{nullptr};
    LabelGroupDelegate* m_labelGroupDelegate{nullptr};
    std::unique_ptr<LabelSelectionController> m_labelSelectionController;
    LabelTableView* m_labelView{nullptr};
    ViewportFittedTableColumns* m_labelTableColumns{nullptr};
    QPlainTextEdit* m_textEdit{nullptr};
    SpecialSymbolController* m_bottomSymbols{nullptr};
    SpecialSymbolController* m_tableSymbols{nullptr};
    CanvasLabelTextEditController* m_canvasTextEditController{nullptr};
    EditorStateController* m_editorStateController{nullptr};
    MainWindowShortcutController* m_shortcutController{nullptr};
    AutomationController* m_automationController{nullptr};
    AutomationShortcutController* m_automationShortcutController{nullptr};
    ProofreadingController* m_proofreadingController{nullptr};
    ProofreadNotesWidget* m_proofreadNotes{nullptr};
    QMenu* m_proofreadingMenu{nullptr};
    ImagePageViewController* m_imagePageViewController{nullptr};
    ProjectViewController* m_projectViewController{nullptr};
    PageSelectorComboBox* m_imageComboBox{nullptr};
    QComboBox* m_insertGroupComboBox{nullptr};
    GroupFilterComboBox* m_groupFilterComboBox{nullptr};
    QComboBox* m_labelGroupComboBox{nullptr};
    QLabel* m_pageSourceLabel{nullptr};
    QLabel* m_warningLabel{nullptr};
    QLabel* m_proofreadingStatusLabel{nullptr};
    QLabel* m_operationMessageLabel{nullptr};
    WorkspaceShell* m_workspace{nullptr};
    QList<QAction*> m_selectionActions;
    QAction* m_imageReviewAction{nullptr};
    QMenu* m_automationMenu{nullptr};
    QSplitter* m_rootSplitter{nullptr};
    QSplitter* m_rightSplitter{nullptr};
    QTimer* m_backupTimer{nullptr};
    QAction* m_openProjectAction{nullptr};
    QAction* m_newProjectAction{nullptr};
    QAction* m_mergeProjectsAction{nullptr};
    QAction* m_reorderPagesAction{nullptr};
    QAction* m_startProofreadingAction{nullptr};
    QAction* m_showProofreadingChangesAction{nullptr};
    QAction* m_compareWithProjectAction{nullptr};
    QAction* m_saveProjectAction{nullptr};
    ProjectRecoveryController* m_recoveryController{nullptr};
    ProjectExternalChangeController* m_externalChangeController{nullptr};
    ProjectSearchPanel* m_searchPanel{nullptr};
    QMenu* m_editMenu{nullptr};
    QAction* m_saveProjectAsAction{nullptr};
    QMenu* m_recentProjectsMenu{nullptr};
    QAction* m_undoAction{nullptr};
    QAction* m_redoAction{nullptr};
    QAction* m_preferencesAction{nullptr};
    QAction* m_quitAction{nullptr};
    QToolButton* m_labelModeButton{nullptr};
    QToolButton* m_selectionModeButton{nullptr};
    QPushButton* m_previousButton{nullptr};
    QPushButton* m_nextButton{nullptr};
    labelqt::services::ProjectController m_projectController;
    labelqt::services::ImagePageCache m_imagePageCache;
    std::unique_ptr<labelqt::services::ProjectWorkflowController> m_projectWorkflowController;
    std::unique_ptr<labelqt::services::LabelEditController> m_labelEditController;
    labelqt::core::AppPreferences m_preferences;
    QPointer<PreferenceDialog> m_preferenceDialog;
    QPointer<ImageReviewWindow> m_imageReview;
    QVector<labelqt::core::AppPreferenceWarning> m_preferenceWarnings;
    int m_currentImageIndex{-1};
    int m_currentLabelIndex{-1};
    bool m_isUpdatingUi{false};
    bool m_isTableEditorShortcutNavigation{false};
    int m_suppressedTableCommitSelectionSourceIndex{-1};
    int m_pendingTextEditImageIndex{-1};
    int m_pendingTextEditLabelIndex{-1};
    QString m_pendingTextEditOldText;
    int m_labelTableMaxTextRows{3};
    QFont m_defaultLabelTableFont;
    QFont m_defaultTextEditFont;
    labelqt::services::SessionStateStore m_sessionStateStore;
    labelqt::core::UndoStack m_undoStack;
    int m_operationMessageSerial{0};
    bool m_automationEditingBlocked{false};
};
