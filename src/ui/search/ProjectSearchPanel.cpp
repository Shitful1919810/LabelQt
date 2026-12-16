#include "ui/search/ProjectSearchPanel.h"
#include "ui/search/ProjectTextSearchModel.h"
#include "ui/widgets/CheckableFilterButton.h"
#include "ui/widgets/SpecialSymbolController.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QAction>
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QKeyEvent>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QSplitter>
#include <QStyle>
#include <QStyledItemDelegate>
#include <QTableView>
#include <QTextLayout>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

using namespace labelqt::services;

namespace {
QTextCharFormat matchFormat()
{
    QTextCharFormat format;
    format.setBackground(QColor("#ffd787"));
    format.setForeground(QColor("#202020"));
    return format;
}

class MatchDelegate final : public QStyledItemDelegate {
public:
    explicit MatchDelegate(ProjectTextSearchModel* model) : QStyledItemDelegate(model), m_model(model) {}

    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        QStyleOptionViewItem opt(option);
        initStyleOption(&opt, index);
        opt.text.clear();
        const auto* style = opt.widget->style();
        style->drawControl(QStyle::CE_ItemViewItem, &opt, painter, opt.widget);
        const auto& hit = m_model->result().matches.at(index.row());
        const auto rect = style->subElementRect(QStyle::SE_ItemViewItemText, &opt, opt.widget).adjusted(6, 0, -8, 0);
        const auto height = opt.fontMetrics.height();
        const auto top = rect.center().y() - height;
        painter->save();
        painter->setClipRect(rect);
        painter->setPen(
            opt.palette.color(opt.state.testFlag(QStyle::State_Selected) ? QPalette::HighlightedText : QPalette::Text));
        painter->drawText(
            rect.x(), top + opt.fontMetrics.ascent(),
            opt.fontMetrics.elidedText(QStringLiteral("%1  /  #%2").arg(hit.imageName).arg(hit.displayNumber),
                                       Qt::ElideMiddle, rect.width()));
        // Shape a short excerpt and keep the hit visible even on long lines.
        const int start = static_cast<int>(std::min<qsizetype>(hit.start, 48));
        auto excerpt = hit.text.mid(hit.start - start, 200);
        excerpt.replace('\n', ' ');
        QTextLayout line(excerpt, opt.font);
        auto format = matchFormat();
        format.setFontWeight(QFont::Bold);
        line.setFormats({{start, static_cast<int>(std::min<qsizetype>(hit.length, 200 - start)), format}});
        line.beginLayout();
        auto run = line.createLine();
        if (run.isValid())
            run.setLineWidth(100000);
        line.endLayout();
        if (run.isValid()) {
            const auto overflow = std::max<qreal>(0, run.naturalTextWidth() - rect.width());
            const auto offset = std::clamp<qreal>(run.cursorToX(start) - rect.width() * .32, 0, overflow);
            line.draw(painter, {rect.x() - offset, qreal(top + height + 2)});
        }
        painter->restore();
    }

private:
    ProjectTextSearchModel* m_model;
};

QTableView* matchTable(ProjectTextSearchModel* model, QWidget* parent)
{
    auto* table = new QTableView(parent);
    table->setModel(model);
    table->setSelectionBehavior(QAbstractItemView::SelectRows);
    table->setSelectionMode(QAbstractItemView::SingleSelection);
    table->setEditTriggers(QAbstractItemView::NoEditTriggers);
    table->verticalHeader()->hide();
    table->setAlternatingRowColors(true);
    table->setShowGrid(false);
    table->horizontalHeader()->hide();
    table->setFrameShape(QFrame::NoFrame);
    table->horizontalHeader()->moveSection(ProjectTextSearchModel::CheckColumn, 0);
    table->horizontalHeader()->setSectionResizeMode(ProjectTextSearchModel::MatchColumn, QHeaderView::Stretch);
    table->setColumnWidth(ProjectTextSearchModel::CheckColumn, 32);
    table->verticalHeader()->setDefaultSectionSize(table->fontMetrics().height() * 2 + 20);
    table->setItemDelegateForColumn(ProjectTextSearchModel::MatchColumn, new MatchDelegate(model));
    table->setMinimumHeight(90);
    return table;
}

void displayMatch(QPlainTextEdit* view, const QString& text, qsizetype start, qsizetype length)
{
    view->setPlainText(text);
    QTextEdit::ExtraSelection hit;
    hit.cursor = view->textCursor();
    hit.cursor.setPosition(static_cast<int>(start));
    view->setTextCursor(hit.cursor);
    hit.cursor.setPosition(static_cast<int>(start + length), QTextCursor::KeepAnchor);
    hit.format = matchFormat();
    view->setExtraSelections({hit});
    view->centerCursor();
}
} // namespace

ProjectSearchPanel::ProjectSearchPanel(Callbacks callbacks, QWidget* shortcutOwner, QWidget* parent)
    : QWidget(parent), m_callbacks(std::move(callbacks))
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 6, 0, 0);
    auto* heading = new QHBoxLayout;
    auto* title = new QLabel(tr("Find in project"), this);
    auto font = title->font();
    font.setWeight(QFont::Medium);
    title->setFont(font);
    heading->addWidget(title, 1);
    m_symbols = new SpecialSymbolController(this);
    heading->addWidget(m_symbols->button());
    auto* close = workspaceui::tool(this, "panel-right-close", tr("Close search"));
    close->setObjectName("closeSearch");
    heading->addWidget(close);
    layout->addLayout(heading);
    layout->addWidget(workspaceui::divider(this, Qt::Horizontal));
    auto* bar = new QHBoxLayout;
    m_query = new QPlainTextEdit(this);
    m_query->setPlaceholderText(tr("Find text"));
    m_query->setFixedHeight(m_query->fontMetrics().lineSpacing() * 2 + 16);
    m_query->setTabChangesFocus(true);
    bar->addWidget(m_query, 1);
    auto* previous = workspaceui::tool(this, "chevron-up", tr("Previous match"));
    auto* next = workspaceui::tool(this, "chevron-down", tr("Next match"));
    m_caseSensitive = new QCheckBox(tr("Match case"), this);
    bar->addWidget(m_caseSensitive);
    layout->addLayout(bar);
    auto* filters = new QHBoxLayout;
    m_scope = new QComboBox(this);
    m_scope->addItems({tr("Whole project"), tr("Current page"), tr("Page range")});
    m_first = new QSpinBox(this);
    m_last = new QSpinBox(this);
    m_first->setRange(1, 1);
    m_last->setRange(1, 1);
    m_first->setToolTip(tr("First page"));
    m_last->setToolTip(tr("Last page"));
    m_first->hide();
    m_last->hide();
    m_groups = new CheckableFilterButton(this);
    m_groups->setTexts(tr("All groups"), tr("No groups"), tr("Groups: %1"));
    filters->addWidget(m_scope, 1);
    m_groups->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    filters->addWidget(m_groups, 1);
    layout->addLayout(filters);
    auto* range = new QHBoxLayout;
    range->addWidget(m_first);
    range->addWidget(m_last);
    layout->addLayout(range);
    auto* replaceBar = new QHBoxLayout;
    m_replacement = new QPlainTextEdit(this);
    m_symbols->attach(m_query);
    m_symbols->attach(m_replacement);
    m_replacement->setPlaceholderText(tr("Replacement text"));
    m_replacement->setFixedHeight(m_query->height());
    m_replacement->setTabChangesFocus(true);
    auto* replaceCurrent = new QPushButton(tr("Replace match"), this);
    replaceBar->addWidget(m_replacement, 1);
    replaceBar->addWidget(replaceCurrent);
    layout->addLayout(replaceBar);
    layout->addWidget(workspaceui::divider(this, Qt::Horizontal));
    auto* resultBar = new QHBoxLayout;
    m_all = new QCheckBox(tr("Select all"), this);
    resultBar->addWidget(m_all);
    resultBar->addStretch();
    m_count = new QLabel(this);
    resultBar->addWidget(m_count);
    resultBar->addWidget(previous);
    resultBar->addWidget(next);
    layout->addLayout(resultBar);
    m_model = new ProjectTextSearchModel(this);
    m_table = matchTable(m_model, this);
    layout->addWidget(m_table, 1);
    auto* footer = new QHBoxLayout;
    m_selected = new QLabel(this);
    m_selected->setWordWrap(true);
    footer->addWidget(m_selected, 1);
    m_replaceSelected = new QPushButton(tr("Preview replacements..."), this);
    m_replaceSelected->setObjectName("previewReplacements");
    replaceCurrent->setEnabled(false);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentChanged, replaceCurrent,
            [replaceCurrent](const QModelIndex& current) {
                replaceCurrent->setEnabled(current.isValid() && current.column() == ProjectTextSearchModel::MatchColumn);
            });
    connect(m_model, &QAbstractItemModel::modelReset, replaceCurrent, [replaceCurrent] { replaceCurrent->setEnabled(false); });
    footer->addWidget(m_replaceSelected);
    layout->addLayout(footer);
    connect(m_all, &QCheckBox::clicked, m_model, &ProjectTextSearchModel::setAllChecked);
    connect(m_model, &QAbstractItemModel::dataChanged, this, &ProjectSearchPanel::updateSelectionSummary);
    connect(m_model, &QAbstractItemModel::modelReset, this, &ProjectSearchPanel::updateSelectionSummary);
    m_timer = new QTimer(this);
    m_timer->setSingleShot(true);
    m_timer->setInterval(180);
    connect(m_timer, &QTimer::timeout, this, &ProjectSearchPanel::search);
    connect(m_query, &QPlainTextEdit::textChanged, this, &ProjectSearchPanel::invalidate);
    connect(m_caseSensitive, &QCheckBox::toggled, this, &ProjectSearchPanel::invalidate);
    connect(m_groups, &CheckableFilterButton::selectionChanged, this, &ProjectSearchPanel::invalidate);
    connect(m_first, &QSpinBox::valueChanged, this, &ProjectSearchPanel::invalidate);
    connect(m_last, &QSpinBox::valueChanged, this, &ProjectSearchPanel::invalidate);
    connect(m_scope, &QComboBox::currentIndexChanged, this, [this](int index) {
        m_first->setVisible(index == 2);
        m_last->setVisible(index == 2);
        invalidate();
    });
    workspaceui::bindRowNavigation(m_table, workspaceui::RowActivation::SingleClick, this,
                                   [this](const QModelIndex& index) {
                                       if (index.column() == ProjectTextSearchModel::MatchColumn)
                                           navigate(index.row());
                                   });
    connect(previous, &QToolButton::clicked, this, [this] { step(-1); });
    connect(next, &QToolButton::clicked, this, [this] { step(1); });
    connect(close, &QToolButton::clicked, this, &ProjectSearchPanel::closeSearch);
    connect(replaceCurrent, &QPushButton::clicked, this, [this] { replace(false); });
    connect(m_replaceSelected, &QPushButton::clicked, this, [this] { replace(true); });
    m_findAction = new QAction(tr("Find in project..."), this);
    m_nextAction = new QAction(tr("Next search match"), this);
    m_previousAction = new QAction(tr("Previous search match"), this);
    for (auto* action : actions())
        shortcutOwner->addAction(action);
    m_findAction->setCheckable(true);
    connect(m_findAction, &QAction::toggled, this, &ProjectSearchPanel::setSearchMode);
    connect(m_nextAction, &QAction::triggered, this, [this] { step(1); });
    connect(m_previousAction, &QAction::triggered, this, [this] { step(-1); });
    hide();
}

ProjectSearchPanel::~ProjectSearchPanel()
{
    for (QObject* child : findChildren<QObject*>())
        disconnect(child, nullptr, this, nullptr);
}
QList<QAction*> ProjectSearchPanel::actions() const
{
    return {m_findAction, m_nextAction, m_previousAction};
}
void ProjectSearchPanel::setPreferences(const labelqt::core::AppPreferences& preferences)
{
    m_symbols->setPreferences(preferences);
    const auto conflicts = preferences.conflictingSearchShortcuts();
    m_findAction->setShortcut(
        conflicts.contains(QStringLiteral("findProjectShortcut")) ? QKeySequence{} : preferences.findProjectShortcut());
    m_nextAction->setShortcut(conflicts.contains(QStringLiteral("nextSearchMatchShortcut"))
                                  ? QKeySequence{}
                                  : preferences.nextSearchMatchShortcut());
    m_previousAction->setShortcut(conflicts.contains(QStringLiteral("previousSearchMatchShortcut"))
                                      ? QKeySequence{}
                                      : preferences.previousSearchMatchShortcut());
}
void ProjectSearchPanel::keyPressEvent(QKeyEvent* event)
{
    if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier) {
        closeSearch();
        event->accept();
        return;
    }
    QWidget::keyPressEvent(event);
}

void ProjectSearchPanel::closeSearch()
{
    m_findAction->setChecked(false);
}

void ProjectSearchPanel::setSearchMode(bool searching)
{
    if (searching)
        m_callbacks.commitEditor();
    else {
        m_timer->stop();
        m_callbacks.clearHighlight();
    }
    setVisible(searching);
    emit searchModeChanged(searching);
    if (searching) {
        search();
        m_query->setFocus();
    }
}

void ProjectSearchPanel::invalidate()
{
    m_callbacks.clearHighlight();
    if (isVisible())
        m_timer->start();
}
void ProjectSearchPanel::currentPageChanged()
{
    if (m_scope->currentIndex() == 1 && m_searchPage != m_callbacks.currentPage())
        invalidate();
}
void ProjectSearchPanel::search()
{
    m_timer->stop();
    const auto& project = m_callbacks.project();
    if (m_knownGroups != project.groups()) {
        m_knownGroups = project.groups();
        QVector<CheckableFilterOption> options;
        for (const auto& group : m_knownGroups)
            options.append({group, group});
        m_groups->setOptions(options);
    }
    m_first->setMaximum(std::max(1, static_cast<int>(project.images().size())));
    m_last->setMaximum(m_first->maximum());
    ProjectTextQuery query;
    query.text = m_query->toPlainText();
    query.caseSensitive = m_caseSensitive->isChecked();
    query.allGroups = m_groups->isAllSelected();
    query.groups = m_groups->selectedKeys();
    m_searchPage = m_callbacks.currentPage();
    if (m_scope->currentIndex() == 1) {
        query.firstPage = query.lastPage = m_searchPage;
        if (m_searchPage < 0)
            query.text.clear();
    }
    if (m_scope->currentIndex() == 2) {
        query.firstPage = m_first->value() - 1;
        query.lastPage = m_last->value() - 1;
    }
    m_model->setResult(ProjectTextSearchService::search(project, query));
    m_count->setText(tr("Matches: %1").arg(m_model->rowCount()));
}
void ProjectSearchPanel::updateSelectionSummary()
{
    const auto& checked = m_model->checkedRows();
    QSet<QPair<int, int>> labels;
    for (int row : checked) {
        const auto& match = m_model->result().matches.at(row);
        labels.insert({match.imageIndex, match.labelIndex});
    }
    m_all->setEnabled(m_model->rowCount() > 0);
    m_all->setChecked(!checked.isEmpty() && checked.size() == m_model->rowCount());
    m_replaceSelected->setEnabled(!checked.isEmpty());
    m_selected->setText(tr("Selected: %1 / %2 labels").arg(checked.size()).arg(labels.size()));
}

void ProjectSearchPanel::navigate(int row)
{
    if (m_callbacks.blocked())
        return;
    m_callbacks.commitEditor();
    if (m_model->result().revision != ProjectTextSearchService::revision(m_callbacks.project())) {
        search();
        return;
    }
    if (row < 0 || row >= m_model->rowCount())
        return;
    const auto match = m_model->result().matches.at(row);
    m_table->setCurrentIndex(m_model->index(row, ProjectTextSearchModel::MatchColumn));
    m_callbacks.navigate(match);
}
void ProjectSearchPanel::step(int delta)
{
    m_findAction->setChecked(true);
    if (m_timer->isActive())
        search();
    const int count = m_model->rowCount();
    if (!count)
        return;
    const int row = m_table->currentIndex().row();
    navigate(row < 0 ? (delta > 0 ? 0 : count - 1) : (row + delta + count) % count);
}
void ProjectSearchPanel::replace(bool all)
{
    if (m_callbacks.blocked())
        return;
    m_callbacks.commitEditor();
    if (m_timer->isActive()) {
        search();
        return;
    }
    const auto result = m_model->result();
    if (result.matches.isEmpty())
        return;
    const QString replacement = m_replacement->toPlainText();
    QVector<LabelTextReplacement> edits;
    if (all)
        edits = previewReplacements(result, replacement);
    else if (m_table->currentIndex().column() == ProjectTextSearchModel::MatchColumn)
        edits = ProjectTextSearchService::replacements(result, {m_table->currentIndex().row()}, replacement);
    if (edits.isEmpty())
        return;
    const auto applied = m_callbacks.apply(result.revision, std::move(edits), tr("Replace project text"));
    if (!applied)
        QMessageBox::warning(this, tr("Replace"), applied.error());
    search();
}

QVector<LabelTextReplacement> ProjectSearchPanel::previewReplacements(const ProjectTextSearchResult& result,
                                                                     const QString& replacement)
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Replacement preview"));
    dialog.resize(900, 540);
    QVBoxLayout layout(&dialog);
    auto* panes = new QSplitter(&dialog);
    layout.addWidget(panes, 1);
    // Keep an independent check state so cancelling never mutates the search panel.
    auto* model = new ProjectTextSearchModel(panes);
    model->setResult(result, m_model->checkedRows());
    auto* table = matchTable(model, panes);
    auto* detail = new QWidget(panes);
    auto* column = new QVBoxLayout(detail);
    column->setContentsMargins(6, 0, 0, 0);
    const auto addText = [column, detail](const QString& name) {
        column->addWidget(new QLabel(name, detail));
        auto* view = new QPlainTextEdit(detail);
        view->setReadOnly(true);
        view->setAccessibleName(name);
        column->addWidget(view, 1);
        return view;
    };
    auto* before = addText(tr("Before"));
    auto* after = addText(tr("After"));
    panes->setChildrenCollapsible(false);
    panes->setSizes({360, 520});
    QLabel summary(&dialog);
    layout.addWidget(&summary);
    QDialogButtonBox buttons(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout.addWidget(&buttons);
    QVector<LabelTextReplacement> edits;
    const auto showRow = [&] {
        const int row = table->currentIndex().row();
        if (row < 0)
            return;
        const auto& hit = result.matches.at(row);
        const auto edit = std::ranges::find_if(edits, [&](const auto& change) {
            return change.imageIndex == hit.imageIndex && change.labelIndex == hit.labelIndex;
        });
        // Results are in reading order. Only earlier checked hits in this label shift the new range.
        qsizetype start = hit.start;
        for (int i = row - 1; i >= 0; --i) {
            const auto& previous = result.matches.at(i);
            if (previous.imageIndex != hit.imageIndex || previous.labelIndex != hit.labelIndex)
                break;
            if (model->checkedRows().contains(i))
                start += replacement.size() - previous.length;
        }
        displayMatch(before, hit.text, hit.start, hit.length);
        displayMatch(after, edit == edits.end() ? hit.text : edit->after, start,
                     model->checkedRows().contains(row) ? replacement.size() : hit.length);
    };
    const auto refresh = [&](const QModelIndex& changed) {
        edits = ProjectTextSearchService::replacements(result, model->checkedRows(), replacement);
        summary.setText(tr("Selected matches: %1; labels to change: %2").arg(model->checkedRows().size()).arg(edits.size()));
        buttons.button(QDialogButtonBox::Ok)->setEnabled(!edits.isEmpty());
        if (changed.isValid() && table->currentIndex().row() != changed.row())
            table->setCurrentIndex(changed.siblingAtColumn(ProjectTextSearchModel::MatchColumn));
        else
            showRow();
    };
    const auto& checked = model->checkedRows();
    if (checked.isEmpty())
        return {};
    table->setCurrentIndex(model->index(*std::ranges::min_element(checked), ProjectTextSearchModel::MatchColumn));
    QObject connections;
    connect(model, &QAbstractItemModel::dataChanged, &connections, refresh);
    connect(table->selectionModel(), &QItemSelectionModel::currentRowChanged, &connections, showRow);
    refresh({});
    connect(&buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(&buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    if (dialog.exec() != QDialog::Accepted)
        return {};
    return edits;
}
