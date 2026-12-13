#include "PageRepairPanel.h"

#include "PageOrderListModel.h"
#include "PageThumbnailView.h"
#include "ui/widgets/WorkspaceTools.h"

#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QSignalBlocker>
#include <QStackedLayout>
#include <QStandardItemModel>
#include <QVBoxLayout>

using labelqt::services::ProjectImageRenameService;

PageRepairPanel::PageRepairPanel(PageOrderListModel* pages, QWidget* parent)
    : QWidget(parent), m_pages(pages), m_inspector(new QWidget(this))
{
    m_views = new QStackedLayout(this);
    auto* empty = new QLabel(tr("No missing images"), this);
    empty->setObjectName("noMissingImages");
    empty->setAlignment(Qt::AlignCenter);
    m_views->addWidget(empty);
    auto* workspace = new QWidget(this);
    m_views->addWidget(workspace);
    auto* layout = new QHBoxLayout(workspace);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* left = new QVBoxLayout;
    left->addWidget(new QLabel(tr("Missing pages"), this));
    m_missing = new QListWidget(this);
    m_missing->setObjectName("missingPages");
    m_missing->setMinimumWidth(120);
    m_missing->setMaximumWidth(215);
    m_missing->setTextElideMode(Qt::ElideMiddle);
    left->addWidget(m_missing, 1);
    auto* folder = new QPushButton(workspaceui::icon("folder-search", palette()), tr("Match in folder..."), this);
    left->addWidget(folder);
    layout->addLayout(left);
    auto* center = new QVBoxLayout;
    auto* header = new QHBoxLayout;
    m_title = new workspaceui::Caption(this);
    header->addWidget(m_title, 1);
    m_assign = new QPushButton(workspaceui::icon("image", palette()), tr("Assign image..."), this);
    header->addWidget(m_assign);
    center->addLayout(header);
    m_tiles = new PageThumbnailView(this);
    m_tiles->setObjectName("repairCandidates");
    m_tiles->setDragDropMode(QAbstractItemView::NoDragDrop);
    m_tiles->setSelectionMode(QAbstractItemView::SingleSelection);
    m_candidates = new QStandardItemModel(this);
    m_tiles->setModel(m_candidates);
    m_tiles->setTileWidth(220);
    center->addWidget(m_tiles, 1);
    layout->addLayout(center, 1);

    auto* side = new QVBoxLayout(m_inspector);
    auto field = [this, side](const QString& name) {
        side->addWidget(new QLabel(name, m_inspector));
        auto* value = new QLabel(m_inspector);
        value->setWordWrap(true);
        value->setTextFormat(Qt::PlainText);
        value->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        value->setTextInteractionFlags(Qt::TextSelectableByMouse);
        side->addWidget(value);
        side->addSpacing(10);
        return value;
    };
    m_source = field(tr("Current image"));
    m_choice = field(tr("Selected source"));
    side->addWidget(workspaceui::divider(m_inspector, Qt::Horizontal));
    m_summary = new QLabel(m_inspector);
    m_summary->setWordWrap(true);
    side->addWidget(m_summary);
    m_queue = new QPushButton(tr("Add to pending"), m_inspector);
    m_queue->setObjectName("queueRepairs");
    side->addWidget(m_queue);
    side->addStretch();
    auto* hint = new QLabel(tr("Only image references will change."), m_inspector);
    hint->setWordWrap(true);
    side->addWidget(hint);
    connect(m_missing, &QListWidget::currentRowChanged, this, &PageRepairPanel::showCandidates);
    connect(folder, &QPushButton::clicked, this, [this] { browse(true); });
    connect(m_assign, &QPushButton::clicked, this, [this] { browse(false); });
    connect(m_tiles->selectionModel(), &QItemSelectionModel::selectionChanged, this, [this] {
        const int source = currentSource();
        if (source < 0)
            return;
        const auto rows = m_tiles->selectionModel()->selectedIndexes();
        if (rows.isEmpty())
            m_selected.remove(source);
        else
            m_selected.insert(source, rows.first().data(PageOrderListModel::PreviewPathRole).toString());
        updateInspector();
    });
    connect(m_queue, &QPushButton::clicked, this, &PageRepairPanel::queueChoices);
}

PageRepairPanel::~PageRepairPanel()
{
    for (auto* object : findChildren<QObject*>())
        disconnect(object, nullptr, this, nullptr);
    if (m_queue)
        disconnect(m_queue, nullptr, this, nullptr);
}

int PageRepairPanel::currentSource() const
{
    const auto* row = m_missing->currentItem();
    return row ? row->data(Qt::UserRole).toInt() : -1;
}

void PageRepairPanel::refresh(int preferredSource)
{
    if (preferredSource < 0)
        preferredSource = currentSource();
    const QSignalBlocker guard(m_missing);
    m_missing->clear();
    int current = 0;
    QSet<int> missing;
    const auto& draft = m_pages->draft();
    for (int source : draft.order()) {
        const auto& image = draft.project().images().at(source);
        if (QFileInfo::exists(image.path))
            continue;
        missing.insert(source);
        if (source == preferredSource)
            current = m_missing->count();
        auto* row = new QListWidgetItem(image.name, m_missing);
        row->setData(Qt::UserRole, source);
        row->setToolTip(image.path);
    }
    m_selected.removeIf([&](auto it) { return !missing.contains(it.key()); });
    m_options.removeIf([&](auto it) { return !missing.contains(it.key()); });
    m_views->setCurrentIndex(missing.isEmpty() ? 0 : 1);
    m_missing->setCurrentRow(current);
    showCandidates();
}

void PageRepairPanel::browse(bool folder, QVector<int> sources)
{
    if (folder) {
        auto path = QFileDialog::getExistingDirectory(this, tr("Match in folder..."));
        if (!path.isEmpty())
            matchFolder(path, sources);
        return;
    }
    const int source = currentSource();
    if (source < 0)
        return;
    const auto& image = m_pages->draft().project().images().at(source);
    auto path = QFileDialog::getOpenFileName(this, tr("Assign image..."), QFileInfo(image.path).absolutePath());
    if (path.isEmpty())
        return;
    if (!m_options[source].contains(path))
        m_options[source].prepend(path);
    m_selected[source] = path;
    showCandidates();
}

void PageRepairPanel::matchFolder(const QString& folder, QVector<int> sources)
{
    const auto& draft = m_pages->draft();
    if (sources.isEmpty())
        sources = draft.order();
    for (int source : sources) {
        if (!draft.order().contains(source))
            continue;
        const auto& image = draft.project().images().at(source);
        if (QFileInfo::exists(image.path))
            continue;
        auto options = ProjectImageRenameService::referenceCandidates(image.path, folder);
        m_options[source] = options;
        m_selected.remove(source);
        if (options.size() == 1 && !draft.pendingItem(source).isChanged())
            m_selected.insert(source, options.first());
    }
    showCandidates();
}

void PageRepairPanel::showCandidates()
{
    const QSignalBlocker guard(m_tiles->selectionModel());
    m_candidates->clear();
    const int source = currentSource();
    m_assign->setEnabled(source >= 0);
    m_title->setText(source < 0 ? QString{} : m_missing->currentItem()->text());
    if (source >= 0) {
        const auto& image = m_pages->draft().project().images().at(source);
        if (!m_options.contains(source) && !image.path.isEmpty())
            m_options[source] =
                ProjectImageRenameService::referenceCandidates(image.path, QFileInfo(image.path).absolutePath());
        const auto paths = m_options.value(source);
        for (const auto& path : paths) {
            auto* item = new QStandardItem(QFileInfo(path).fileName());
            item->setData(path, PageOrderListModel::PreviewPathRole);
            item->setToolTip(path);
            item->setEditable(false);
            m_candidates->appendRow(item);
            if (m_selected.value(source) == path)
                m_tiles->setCurrentIndex(item->index());
        }
    }
    updateInspector();
}

void PageRepairPanel::updateInspector()
{
    const auto& draft = m_pages->draft();
    int queued = 0;
    for (int i = 0; i < m_missing->count(); ++i) {
        auto* row = m_missing->item(i);
        const int source = row->data(Qt::UserRole).toInt();
        const bool pending = draft.pendingItem(source).isChanged();
        queued += pending;
        const auto name = m_selected.contains(source) ? "image" : pending ? "check" : "triangle-alert";
        const auto key = QString::fromLatin1(name);
        if (row->data(Qt::UserRole + 1) != key) {
            row->setData(Qt::UserRole + 1, key);
            row->setIcon(workspaceui::icon(key, palette()));
        }
    }
    const auto source = currentSource();
    const auto target = m_selected.value(source, draft.pendingItem(source).newPath);
    m_source->setText(source >= 0 ? draft.project().images().at(source).name : QString());
    m_choice->setText(target.isEmpty() || (!m_selected.contains(source) && !draft.pendingItem(source).isChanged())
                          ? tr("Not selected")
                          : target);
    m_summary->setText(
        tr("Missing: %1   Selected: %2   Pending: %3").arg(m_missing->count()).arg(m_selected.size()).arg(queued));
    m_queue->setEnabled(!m_selected.isEmpty());
}

void PageRepairPanel::queueChoices()
{
    const auto& draft = m_pages->draft();
    const auto plan = ProjectImageRenameService::referencePlan(draft.project(), m_selected);
    const auto candidate = draft.preview(plan);
    if (!candidate.isValid()) {
        QMessageBox::warning(this, window()->windowTitle(), candidate.error);
        return;
    }
    m_selected.clear();
    m_pages->setPendingRenamePlan(plan);
    showCandidates();
}
