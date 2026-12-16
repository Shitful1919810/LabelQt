#include "ui/project/PageOrderDialog.h"

#include "MergeCandidatePreview.h"
#include "PageRepairPanel.h"
#include "PageThumbnailView.h"
#include "services/project/ProjectPageOrderService.h"
#include "ui/labeltable/ViewportFittedTableColumns.h"
#include "ui/project/ImageRenamePreviewWidget.h"
#include "ui/project/PageOrderListModel.h"
#include "ui/widgets/DialogWindowUtils.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QButtonGroup>
#include <QStackedWidget>

#include <QAbstractItemView>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QItemSelection>
#include <QLabel>
#include <QMenu>
#include <QMessageBox>
#include <QPainter>
#include <QPushButton>
#include <QScopedValueRollback>
#include <QSet>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QStyledItemDelegate>
#include <QTabWidget>
#include <QTableView>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {
constexpr int defaultPageOrderImageNameColumnWidth = 340;
constexpr int defaultPageOrderRenamePreviewColumnWidth = 300;
constexpr int defaultPageOrderRenameStatusColumnWidth = 300;
constexpr int defaultPageOrderOriginalIndexColumnWidth = 80;
constexpr int minimumPageOrderImageNameColumnWidth = 160;
constexpr int minimumPageOrderRenamePreviewColumnWidth = 160;
constexpr int minimumPageOrderRenameStatusColumnWidth = 100;
constexpr int minimumPageOrderOriginalIndexColumnWidth = 60;

class RenameStatusDelegate final : public QStyledItemDelegate {
public:
    explicit RenameStatusDelegate(QObject* parent = nullptr) : QStyledItemDelegate(parent) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem adjustedOption(option);
        initStyleOption(&adjustedOption, index);
        const QVariant foreground = index.data(Qt::ForegroundRole);
        if (foreground.canConvert<QColor>()) {
            const QColor color = foreground.value<QColor>();
            adjustedOption.palette.setColor(QPalette::Text, color);
            adjustedOption.palette.setColor(QPalette::HighlightedText, color.lighter(145));
        }
        QStyledItemDelegate::paint(painter, adjustedOption, index);
    }
};
} // namespace

PageOrderDialog::PageOrderDialog(const labelqt::core::Project& project, labelqt::core::AppPreferences preferences,
                                 QWidget* parent, bool enableImageRename, int initialPage)
    : QDialog(parent), m_preferences(std::move(preferences)), m_enableImageRename(enableImageRename),
      m_pageOrderModel(new PageOrderListModel(project, this))
{
    buildUi(initialPage);
}

QVector<int> PageOrderDialog::pageOrder() const
{
    if (m_orderApplied) {
        QVector<int> identity;
        for (int i = 0; i < m_pageOrderModel->rowCount(); ++i)
            identity.append(i);
        return identity;
    }
    return m_pageOrderModel->pageOrder();
}

bool PageOrderDialog::hasPageOrderChanges() const
{
    const auto& draft = m_pageOrderModel->draft();
    return !m_orderApplied && (draft.order().size() != draft.project().images().size() ||
                               !labelqt::services::ProjectPageOrderService::isIdentityOrder(draft.order()));
}

bool PageOrderDialog::hasPendingImageRenamePlan() const noexcept
{
    return m_pageOrderModel->draft().pending().hasChanges();
}

labelqt::services::ProjectImageRenamePlan PageOrderDialog::pendingImageRenamePlan() const
{
    return m_pageOrderModel->draft().pending();
}

void PageOrderDialog::setPendingImageRenameHandler(
    std::function<bool(const labelqt::services::ProjectImageRenamePlan&)> handler)
{
    m_pendingImageRenameHandler = std::move(handler);
}

void PageOrderDialog::done(int result)
{
    saveTableColumnWidths();
    QDialog::done(result);
}

void PageOrderDialog::buildUi(int initialPage)
{
    setWindowTitle(tr("Manage Pages"));
    labelqt::ui::configureLargeDialogWindow(*this, QSize(1100, 760));

    auto* rootLayout = new QVBoxLayout(this);
    auto* header = new QHBoxLayout;
    auto* views = new QButtonGroup(this);
    auto* list = workspaceui::tool(this, "list", tr("List"), true);
    auto* grid = workspaceui::tool(this, "layout-grid", tr("Thumbnails"), true);
    grid->setObjectName("showPageThumbnails");
    list->setObjectName("showPageTable");
    for (auto* view : {list, grid}) {
        view->setCheckable(true);
        views->addButton(view);
        header->addWidget(view);
    }
    header->addWidget(workspaceui::divider(this));

    m_movePageUpButton = workspaceui::tool(this, "chevron-up", tr("Move selected pages up"), true);
    m_movePageDownButton = workspaceui::tool(this, "chevron-down", tr("Move selected pages down"), true);
    m_removePageButton = workspaceui::tool(this, "trash-2", tr("Remove selected pages from the project"), true);
    m_movePageUpButton->setText(tr("Up"));
    m_movePageDownButton->setText(tr("Down"));
    m_removePageButton->setObjectName("removeSelectedPages");
    m_removePageButton->setText(tr("Remove"));
    header->addWidget(m_movePageUpButton);
    header->addWidget(m_movePageDownButton);
    header->addWidget(m_removePageButton);
    header->addWidget(workspaceui::divider(this));
    auto* undoButton = workspaceui::tool(this, "undo-2", tr("Undo draft edit"));
    auto* redoButton = workspaceui::tool(this, "redo-2", tr("Redo draft edit"));
    header->addWidget(undoButton);
    header->addWidget(redoButton);
    auto& undo = m_pageOrderModel->undoStack();
    undo.setChangedCallback([this, undoButton, redoButton] {
        undoButton->setEnabled(m_pageOrderModel->undoStack().canUndo());
        redoButton->setEnabled(m_pageOrderModel->undoStack().canRedo());
    });
    connect(undoButton, &QToolButton::clicked, this, [this] { m_pageOrderModel->undoStack().undo(); });
    connect(redoButton, &QToolButton::clicked, this, [this] { m_pageOrderModel->undoStack().redo(); });

    header->addStretch();
    rootLayout->addLayout(header);
    rootLayout->addWidget(workspaceui::divider(this, Qt::Horizontal));

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    splitter->setChildrenCollapsible(false);
    auto* work = new QStackedWidget(splitter);
    work->addWidget(buildPageViews());
    auto bindPageKey = [this](const QKeySequence& key, QToolButton* button) {
        auto* shortcut = new QShortcut(key, m_views, button, &QToolButton::click, Qt::WidgetWithChildrenShortcut);
        shortcut->setAutoRepeat(false);
    };
    bindPageKey(Qt::Key_Delete, m_removePageButton);
    bindPageKey(m_preferences.undoShortcut(), undoButton);
    bindPageKey(m_preferences.redoShortcut(), redoButton);
    m_inspector = new QTabWidget(splitter);
    m_inspector->setObjectName("pageInspector");
    m_inspector->setDocumentMode(true);
    m_inspector->setMinimumWidth(275);
    m_inspector->setMaximumWidth(470);
    m_inspector->addTab(buildOrderInspector(), tr("Order"));
    if (m_enableImageRename) {
        m_inspector->addTab(buildRenameInspector(), tr("Batch rename"));
        m_repair = new PageRepairPanel(m_pageOrderModel, work);
        work->addWidget(m_repair);
        m_inspector->addTab(m_repair->inspector(), tr("Repair"));
    }
    splitter->setStretchFactor(0, 1);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({810, 285});
    rootLayout->addWidget(splitter, 1);
    auto switchView = [this, list, grid, work] {
        const bool repair = m_inspector->currentIndex() == 2;
        for (auto* view : {list, grid})
            view->setEnabled(!repair);
        work->setCurrentIndex(repair ? 1 : 0);
        if (repair) {
            m_repair->refresh(m_pageOrderModel->sourceIndexForRow(m_pageTable->currentIndex().row()));
        }
        else {
            const bool rename = m_inspector->currentIndex() == 1;
            m_pageTableColumns->setColumnVisible(PageOrderListModel::RenameStatusColumn, rename);
            (rename ? list : grid)->setChecked(true);
            updateImageRenamePreview();
        }
        updatePageActionButtons();
        updatePreview(m_pageTable->currentIndex());
    };
    connect(m_inspector, &QTabWidget::currentChanged, this, switchView);
    connect(grid, &QToolButton::toggled, this, [this](bool tiles) {
        auto* view = tiles ? static_cast<QAbstractItemView*>(m_grid) : m_pageTable;
        m_views->setCurrentWidget(view);
        const auto current = view->currentIndex();
        if (current.isValid())
            view->scrollTo(current.siblingAtColumn(0));
        view->setFocus();
    });
    grid->setChecked(true);
    connect(m_pageTable->selectionModel(), &QItemSelectionModel::currentChanged, this,
            [this](const QModelIndex& current) { updatePreview(current); });
    connect(m_pageTable->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this]() {
        updatePageActionButtons();
        if (!m_restoringSelection && m_targetScope && m_targetScope->currentIndex() == 0)
            updateImageRenamePreview();
    });
    connect(m_movePageUpButton, &QToolButton::clicked, this,
            [this] { m_pageOrderModel->moveSourceIndexes(selectedPageSourceIndexes(), -1); });
    connect(m_movePageDownButton, &QToolButton::clicked, this,
            [this] { m_pageOrderModel->moveSourceIndexes(selectedPageSourceIndexes(), 1); });
    connect(m_removePageButton, &QToolButton::clicked, this,
            [this] { m_pageOrderModel->removeSourceIndexes(selectedPageSourceIndexes()); });
    connect(m_pageOrderModel, &QAbstractItemModel::modelReset, this, &PageOrderDialog::restorePageSelection);
    if (m_enableImageRename)
        header->addWidget(buildPageMenu());

    auto* footer = new QHBoxLayout;
    m_pageCount = new QLabel(this);
    footer->addWidget(m_pageCount, 1);
    if (m_pageOrderModel->rowCount() > 0) {
        const int row = std::clamp(initialPage, 0, m_pageOrderModel->rowCount() - 1);
        m_pageTable->setCurrentIndex(m_pageOrderModel->index(row, 0));
        // The thumbnail grid only knows its wrapping width after the first layout.
        QTimer::singleShot(0, m_grid, [grid = m_grid] { grid->scrollTo(grid->currentIndex()); });
    }
    connect(m_pageOrderModel, &PageOrderListModel::draftChanged, this, &PageOrderDialog::refreshDraftUi);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    if (m_enableImageRename) {
        m_jumpButton = buttons->addButton(tr("Go to page"), QDialogButtonBox::ActionRole);
        m_jumpButton->setObjectName("jumpToPage");
        m_jumpButton->setAutoDefault(false);
        connect(m_jumpButton, &QPushButton::clicked, this, &PageOrderDialog::jumpRequested);
    }
    refreshDraftUi();
    connect(buttons, &QDialogButtonBox::accepted, this, [this] { acceptRequested(); });
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    footer->addWidget(buttons);
    rootLayout->addLayout(footer);
}

QToolButton* PageOrderDialog::buildPageMenu()
{
    auto* pendingMenu = workspaceui::tool(this, "ellipsis", tr("Pending operations"));
    pendingMenu->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(pendingMenu);
    auto* clearSelected = menu->addAction(tr("Clear selected pending operations"), this, [this] {
        m_pageOrderModel->clearPendingSourceIndexes(selectedPageSourceIndexes());
    });
    auto* clearAll = menu->addAction(tr("Clear all pending operations"), this,
                                     [this] { m_pageOrderModel->clearPendingRenamePlan(); });
    menu->addSeparator();
    auto* assign = menu->addAction(tr("Assign image..."), this, [this] { showRepair(false); });
    auto* match = menu->addAction(tr("Match in folder..."), this, [this] { showRepair(true); });
    connect(menu, &QMenu::aboutToShow, this, [this, assign, match, clearSelected, clearAll] {
        const auto selected = selectedPageSourceIndexes();
        clearAll->setEnabled(hasPendingImageRenamePlan());
        clearSelected->setEnabled(std::ranges::any_of(
            selected, [this](int source) { return m_pageOrderModel->draft().pendingItem(source).included; }));
        const bool missing = std::ranges::any_of(selected, [this](int source) {
            return !QFileInfo::exists(m_pageOrderModel->draft().project().images().at(source).path);
        });
        assign->setEnabled(missing && selected.size() == 1);
        match->setEnabled(missing);
    });
    pendingMenu->setMenu(menu);
    connect(m_inspector, &QTabWidget::currentChanged, pendingMenu,
            [pendingMenu](int tab) { pendingMenu->setEnabled(tab != 2); });
    auto attachMenu = [this, menu](QAbstractItemView* view) {
        view->setContextMenuPolicy(Qt::CustomContextMenu);
        connect(view, &QAbstractItemView::customContextMenuRequested, this, [this, view, menu](const QPoint& point) {
            const auto index = view->indexAt(point);
            if (index.isValid() && !view->selectionModel()->isSelected(index))
                m_pageTable->selectRow(index.row());
            menu->popup(view->viewport()->mapToGlobal(point));
        });
    };
    attachMenu(m_pageTable);
    attachMenu(m_grid);
    return pendingMenu;
}

void PageOrderDialog::configureTableColumns()
{
    restoreTableColumnWidths();
    m_pageTable->setColumnHidden(PageOrderListModel::RenamePreviewColumn, !m_enableImageRename);
    m_pageTable->setColumnHidden(PageOrderListModel::RenameStatusColumn, true);
    const auto originalWidth =
        std::max(minimumPageOrderOriginalIndexColumnWidth,
                 m_pageTable->horizontalHeader()->sectionSizeHint(PageOrderListModel::OriginalIndexColumn));
    m_pageTableColumns = new ViewportFittedTableColumns(
        m_pageTable,
        {
            {PageOrderListModel::ImageNameColumn, defaultPageOrderImageNameColumnWidth,
             minimumPageOrderImageNameColumnWidth, true},
            {PageOrderListModel::RenamePreviewColumn, defaultPageOrderRenamePreviewColumnWidth,
             minimumPageOrderRenamePreviewColumnWidth, true},
            {PageOrderListModel::RenameStatusColumn, defaultPageOrderRenameStatusColumnWidth,
             minimumPageOrderRenameStatusColumnWidth, true},
            {PageOrderListModel::OriginalIndexColumn, defaultPageOrderOriginalIndexColumnWidth, originalWidth, false},
        },
        this);
    m_pageTableColumns->fitToViewport();
    connect(m_pageTable->horizontalHeader(), &QHeaderView::sectionResized, m_pageTableColumns,
            &ViewportFittedTableColumns::rebalanceFromSectionResize);
}

QWidget* PageOrderDialog::buildPageViews()
{
    auto* pageListPanel = new QWidget;
    auto* pageListLayout = new QVBoxLayout(pageListPanel);
    pageListLayout->setContentsMargins(0, 0, 6, 0);
    auto* controls = new QHBoxLayout;
    auto* size = new QSlider(Qt::Horizontal, pageListPanel);
    size->setRange(132, 320);
    size->setValue(192);
    size->setMaximumWidth(140);
    size->setAccessibleName(tr("Thumbnail size"));
    controls->addStretch();
    controls->addWidget(new QLabel(tr("Thumbnail size"), pageListPanel));
    controls->addWidget(size);
    auto* panel = new QWidget(pageListPanel);
    panel->setLayout(controls);
    controls->setContentsMargins(4, 0, 6, 0);
    pageListLayout->addWidget(panel);
    m_pageTable = new QTableView(pageListPanel);
    m_pageTable->setModel(m_pageOrderModel);
    m_pageTable->setMinimumWidth(320);
    m_pageTable->verticalHeader()->setDefaultAlignment(Qt::AlignCenter);
    m_pageTable->setItemDelegateForColumn(PageOrderListModel::RenameStatusColumn,
                                          new RenameStatusDelegate(m_pageTable));
    configureTableColumns();
    m_pageTable->setShowGrid(false);
    m_pageTable->setAlternatingRowColors(true);
    m_views = new QStackedWidget(pageListPanel);
    m_views->addWidget(m_pageTable);
    m_grid = new PageThumbnailView(m_views);
    m_grid->setModel(m_pageOrderModel);
    m_grid->setSelectionModel(m_pageTable->selectionModel());
    for (QAbstractItemView* view :
         {static_cast<QAbstractItemView*>(m_grid), static_cast<QAbstractItemView*>(m_pageTable)}) {
        view->setSelectionBehavior(QAbstractItemView::SelectRows);
        view->setSelectionMode(QAbstractItemView::ExtendedSelection);
        view->setDragDropMode(QAbstractItemView::InternalMove);
        view->setDefaultDropAction(Qt::MoveAction);
        view->setDragDropOverwriteMode(false);
        view->setDropIndicatorShown(true);
    }
    m_views->addWidget(m_grid);
    pageListLayout->addWidget(m_views, 3);

    panel->hide();
    connect(m_views, &QStackedWidget::currentChanged, panel, [panel](int view) { panel->setVisible(view == 1); });
    connect(size, &QSlider::valueChanged, m_grid, &PageThumbnailView::setTileWidth);
    return pageListPanel;
}

QWidget* PageOrderDialog::buildOrderInspector()
{
    auto* order = new QWidget;
    auto* layout = new QVBoxLayout(order);
    m_pageName = new workspaceui::Caption(order);
    auto font = m_pageName->font();
    font.setWeight(QFont::Medium);
    m_pageName->setFont(font);
    layout->addWidget(m_pageName);
    m_preview = new MergeCandidatePreview(m_preferences, m_pageOrderModel->draft().project().groups(), order);
    m_preview->setMaximumHeight(480);
    layout->addWidget(m_preview, 1);
    m_details = new QLabel(order);
    m_details->setWordWrap(true);
    layout->addWidget(m_details);
    layout->addWidget(workspaceui::divider(order, Qt::Horizontal));
    auto* move = new QHBoxLayout;
    m_destination = new QSpinBox(order);
    m_destination->setAccessibleName(tr("First page after moving"));
    move->addWidget(new QLabel(tr("Move to"), order));
    move->addWidget(m_destination);
    m_moveToButton = workspaceui::tool(order, "move", tr("Move"), true);
    move->addWidget(m_moveToButton);
    move->addStretch();
    layout->addLayout(move);
    connect(m_moveToButton, &QToolButton::clicked, this,
            [this] { m_pageOrderModel->moveToRow(selectedPageSourceIndexes(), m_destination->value() - 1); });
    layout->addStretch();
    return order;
}

QWidget* PageOrderDialog::buildRenameInspector()
{
    auto* rename = new QWidget;
    auto* layout = new QVBoxLayout(rename);
    m_targetScope = new QComboBox(rename);
    m_targetScope->addItems({tr("Selected pages"), tr("All pages")});
    layout->addWidget(m_targetScope);
    m_imageRenameWidget = new ImageRenamePreviewWidget(m_pageOrderModel->draft(), rename);
    connect(m_imageRenameWidget, &ImageRenamePreviewWidget::renameQueued, m_pageOrderModel,
            &PageOrderListModel::setPendingRenamePlan);
    connect(m_imageRenameWidget, &ImageRenamePreviewWidget::previewChanged, m_pageOrderModel,
            &PageOrderListModel::setRenamePlan);
    layout->addWidget(m_imageRenameWidget);
    layout->addStretch();
    connect(m_targetScope, &QComboBox::currentIndexChanged, this, &PageOrderDialog::updateImageRenamePreview);
    return rename;
}

void PageOrderDialog::jumpRequested()
{
    const auto rows = m_pageTable->selectionModel()->selectedRows();
    if (rows.size() != 1)
        return;

    const int row = rows.front().row();
    if (hasPageOrderChanges() || hasPendingImageRenamePlan()) {
        QMessageBox prompt(QMessageBox::Question, windowTitle(),
                           tr("Apply page changes before going to the selected page?"), QMessageBox::Cancel, this);
        auto* apply = prompt.addButton(tr("Apply and go"), QMessageBox::AcceptRole);
        auto* discard = prompt.addButton(tr("Discard and go"), QMessageBox::DestructiveRole);
        prompt.setDefaultButton(QMessageBox::Cancel);
        prompt.exec();
        if (prompt.clickedButton() == discard) {
            // Reject the draft but navigate in the original project order.
            m_jumpTarget = m_pageOrderModel->sourceIndexForRow(row);
            reject();
            return;
        }
        if (prompt.clickedButton() != apply)
            return;
    }
    acceptRequested(row);
}

void PageOrderDialog::acceptRequested(std::optional<int> target)
{
    if (m_repair && m_repair->hasUnqueuedChoices()) {
        if (QMessageBox::question(
                this, windowTitle(), tr("Some image choices have not been added to pending. Discard these choices?"),
                QMessageBox::Discard | QMessageBox::Cancel, QMessageBox::Cancel) != QMessageBox::Discard)
            return;
    }
    if (hasPendingImageRenamePlan() && m_pendingImageRenameHandler) {
        auto plan = pendingImageRenamePlan();
        plan.finalPageOrder = pageOrder();
        if (!m_pendingImageRenameHandler(plan)) {
            return;
        }
        m_orderApplied = true;
    }
    m_jumpTarget = target;
    accept();
}

void PageOrderDialog::updatePreview(const QModelIndex& currentIndex)
{
    if (!m_inspector || m_inspector->currentIndex() != 0)
        return;
    const int sourceIndex = m_pageOrderModel->sourceIndexForRow(currentIndex.row());
    if (sourceIndex < 0 || !currentIndex.isValid()) {
        m_preview->clear();
        m_previewSource = -1;
        m_pageName->clear();
        m_pageName->setToolTip({});
        m_details->clear();
        return;
    }
    const auto image = m_pageOrderModel->previewImage(sourceIndex);
    m_pageName->setText(image.name);
    m_pageName->setToolTip(image.path);
    const auto labels = std::ranges::count_if(image.labels, [](const auto& label) { return !label.isDeleted(); });
    m_details->setText(tr("Position: %1 / %2\nOriginal: %3\nLabels: %4")
                           .arg(currentIndex.row() + 1)
                           .arg(m_pageOrderModel->rowCount())
                           .arg(sourceIndex + 1)
                           .arg(labels));
    if (sourceIndex != m_previewSource || image.path != m_previewPath) {
        m_previewSource = sourceIndex;
        m_previewPath = image.path;
        m_preview->restoreView(0, {0.5, 0.5});
        m_preview->setCandidate(image);
    }
}

void PageOrderDialog::updateImageRenamePreview()
{
    if (!m_imageRenameWidget || m_inspector->currentIndex() != 1) {
        return;
    }
    m_imageRenameWidget->refreshTargets(renameTargetSourceIndexes());
}

void PageOrderDialog::updatePageActionButtons()
{
    const auto selected = m_pageTable->selectionModel()->selectedRows();
    const int count = static_cast<int>(selected.size());
    const int rows = m_pageOrderModel->rowCount();
    const bool active = m_inspector->currentIndex() != 2 && count > 0;
    const auto [first, last] = std::ranges::minmax_element(selected, {}, &QModelIndex::row);
    m_destination->setRange(1, std::max(1, rows - count + 1));
    m_destination->setValue(active ? first->row() + 1 : 1);
    m_moveToButton->setEnabled(active && count < rows);
    m_movePageUpButton->setEnabled(active && last->row() >= count);
    m_movePageDownButton->setEnabled(active && first->row() < rows - count);
    m_removePageButton->setEnabled(active);
    if (m_jumpButton)
        m_jumpButton->setEnabled(active && count == 1);
}

void PageOrderDialog::restoreTableColumnWidths()
{
    if (m_pageTable == nullptr || m_pageTable->horizontalHeader() == nullptr) {
        return;
    }

    QHeaderView* header = m_pageTable->horizontalHeader();
    const QSignalBlocker blocker(header);
    const QVector<int> defaultWidths = {
        defaultPageOrderImageNameColumnWidth,
        defaultPageOrderRenamePreviewColumnWidth,
        defaultPageOrderRenameStatusColumnWidth,
        defaultPageOrderOriginalIndexColumnWidth,
    };
    const QVector<int> minimumWidths = {
        minimumPageOrderImageNameColumnWidth,
        minimumPageOrderRenamePreviewColumnWidth,
        minimumPageOrderRenameStatusColumnWidth,
        minimumPageOrderOriginalIndexColumnWidth,
    };
    const QVector<int> widths = m_sessionStateStore.pageOrderColumnWidths(defaultWidths);
    const int columnCount =
        std::min(static_cast<int>(widths.size()), static_cast<int>(PageOrderListModel::ColumnCount));
    for (int column = 0; column < columnCount; ++column) {
        header->resizeSection(column, std::max(minimumWidths.at(column), widths.at(column)));
    }
}

void PageOrderDialog::saveTableColumnWidths() const
{
    if (!m_enableImageRename)
        return;
    const auto previous = m_sessionStateStore.pageOrderColumnWidths(
        {defaultPageOrderImageNameColumnWidth, defaultPageOrderRenamePreviewColumnWidth,
         defaultPageOrderRenameStatusColumnWidth, defaultPageOrderOriginalIndexColumnWidth});
    m_sessionStateStore.savePageOrderColumnWidths(m_pageTableColumns->visibleWidths(previous));
}

QVector<int> PageOrderDialog::selectedPageSourceIndexes() const
{
    auto rows = m_pageTable->selectionModel()->selectedRows();
    std::ranges::sort(rows, {}, &QModelIndex::row);
    QVector<int> sources;
    sources.reserve(rows.size());
    for (const auto& row : rows)
        sources.append(m_pageOrderModel->sourceIndexForRow(row.row()));
    return sources;
}

QVector<int> PageOrderDialog::renameTargetSourceIndexes() const
{
    return m_targetScope->currentIndex() == 1 ? m_pageOrderModel->pageOrder() : selectedPageSourceIndexes();
}

PageOrderDialog::~PageOrderDialog()
{
    m_pageOrderModel->undoStack().setChangedCallback({});
    for (QObject* child : findChildren<QObject*>())
        disconnect(child, nullptr, this, nullptr);
}

void PageOrderDialog::refreshDraftUi()
{
    if (m_repair && m_inspector->currentIndex() == 2)
        m_repair->refresh();
    updateImageRenamePreview();
    m_pageCount->setText(tr("Pages: %1").arg(m_pageOrderModel->rowCount()));
    updatePageActionButtons();
    updatePreview(m_pageTable->currentIndex());
}

void PageOrderDialog::restorePageSelection()
{
    const auto sources = m_pageOrderModel->lastMovedSourceIndexes();
    if (sources.isEmpty())
        return;
    const QSet<int> selected(sources.cbegin(), sources.cend());
    QItemSelection selection;
    const auto order = m_pageOrderModel->pageOrder();
    for (int row = 0; row < order.size(); ++row) {
        if (!selected.contains(order.at(row)))
            continue;
        const int first = row;
        while (row + 1 < order.size() && selected.contains(order.at(row + 1)))
            ++row;
        selection.select(m_pageOrderModel->index(first, 0), m_pageOrderModel->index(row, 0));
    }
    if (selection.isEmpty())
        return;

    // draftChanged refreshes the rename preview once the selection is complete.
    QScopedValueRollback restoring(m_restoringSelection, true);
    auto* model = m_pageTable->selectionModel();
    model->select(selection, QItemSelectionModel::ClearAndSelect | QItemSelectionModel::Rows);
    model->setCurrentIndex(selection.first().topLeft(), QItemSelectionModel::NoUpdate);
}

void PageOrderDialog::showRepair(bool folder)
{
    const auto indexes = selectedPageSourceIndexes();
    if (indexes.isEmpty())
        return;
    if (!folder && (indexes.size() != 1 ||
                    QFileInfo::exists(m_pageOrderModel->draft().project().images().at(indexes.first()).path))) {
        QMessageBox::information(this, windowTitle(), tr("Select one missing page."));
        return;
    }
    m_inspector->setCurrentIndex(2);
    m_repair->refresh(indexes.first());
    m_repair->browse(folder, indexes);
}
