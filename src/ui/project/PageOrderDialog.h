#pragma once

#include "core/AppPreferences.h"
#include "core/Project.h"
#include "services/project/ProjectImageRenameService.h"
#include "services/project/SessionStateStore.h"

#include <QDialog>
#include <QVector>

#include <functional>
#include <optional>

class MergeCandidatePreview;
class QSpinBox;
class PageRepairPanel;
class QTabWidget;
class QStackedWidget;
class QTableView;
class PageThumbnailView;
class QModelIndex;
class PageOrderListModel;
class QToolButton;
class ViewportFittedTableColumns;
class ImageRenamePreviewWidget;
class QComboBox;
class QLabel;

class PageOrderDialog final : public QDialog {
    Q_OBJECT

public:
    PageOrderDialog(const labelqt::core::Project& project, labelqt::core::AppPreferences preferences,
                    QWidget* parent = nullptr, bool enableImageRename = false, int initialPage = 0);
    ~PageOrderDialog() override;

    QVector<int> pageOrder() const;
    bool hasPageOrderChanges() const;
    std::optional<int> jumpTarget() const { return m_jumpTarget; }
    bool hasPendingImageRenamePlan() const noexcept;
    labelqt::services::ProjectImageRenamePlan pendingImageRenamePlan() const;
    void setPendingImageRenameHandler(std::function<bool(const labelqt::services::ProjectImageRenamePlan&)> handler);

public slots:
    void done(int result) override;

private:
    void buildUi(int initialPage);
    QWidget* buildOrderInspector();
    QWidget* buildRenameInspector();
    QWidget* buildPageViews();
    QToolButton* buildPageMenu();
    void configureTableColumns();
    void showRepair(bool folder);
    void jumpRequested();
    void acceptRequested(std::optional<int> target = std::nullopt);
    void updatePreview(const QModelIndex& currentIndex);
    void updateImageRenamePreview();
    void updatePageActionButtons();
    void restoreTableColumnWidths();
    void saveTableColumnWidths() const;
    QVector<int> selectedPageSourceIndexes() const;
    QVector<int> renameTargetSourceIndexes() const;
    void refreshDraftUi();
    void restorePageSelection();

    labelqt::core::AppPreferences m_preferences;
    bool m_enableImageRename{false};
    labelqt::services::SessionStateStore m_sessionStateStore;
    QStackedWidget* m_views{};
    QTabWidget* m_inspector{};
    MergeCandidatePreview* m_preview{};
    PageRepairPanel* m_repair{};
    QLabel* m_pageName{};
    QLabel* m_details{};
    QSpinBox* m_destination{};
    int m_previewSource{-1};
    QString m_previewPath;
    PageThumbnailView* m_grid{nullptr};
    QTableView* m_pageTable{nullptr};
    ViewportFittedTableColumns* m_pageTableColumns{nullptr};
    PageOrderListModel* m_pageOrderModel{nullptr};
    QToolButton* m_movePageUpButton{nullptr};
    QToolButton* m_movePageDownButton{nullptr};
    QToolButton* m_moveToButton{nullptr};
    QToolButton* m_removePageButton{nullptr};
    ImageRenamePreviewWidget* m_imageRenameWidget{nullptr};
    std::function<bool(const labelqt::services::ProjectImageRenamePlan&)> m_pendingImageRenameHandler;
    QComboBox* m_targetScope{nullptr};
    QLabel* m_pageCount{nullptr};
    bool m_restoringSelection{false};
    QPushButton* m_jumpButton{};
    std::optional<int> m_jumpTarget;
    bool m_orderApplied{false};
};
