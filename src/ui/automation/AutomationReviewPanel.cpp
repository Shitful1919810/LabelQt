#include "ui/automation/AutomationReviewPanel.h"
#include "ui/widgets/WorkspaceTools.h"

#include "services/proofread/TextDiffHtmlRenderer.h"
#include <QAction>
#include <QHeaderView>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSplitter>
#include <QTableView>
#include <QTextBrowser>
#include <QVBoxLayout>

using namespace labelqt::services;

namespace {
QString impactSummary(const StructureImpact& impact)
{
    return AutomationReviewPanel::tr(
               "Affected pages: %1. Labels: %2 (%3 outside the target, including deleted labels).")
        .arg(impact.affectedPages.size())
        .arg(impact.affectedLabels)
        .arg(impact.outsideTargets);
}

QString planDetails(const AutomationReview& review)
{
    const auto& structure = review.structure;
    const auto& impact = review.impact;
    QStringList lines;
    for (const auto& group : structure.created)
        lines.append(AutomationReviewPanel::tr("Create group: %1").arg(group.name));
    for (auto it = structure.renamed.cbegin(); it != structure.renamed.cend(); ++it)
        lines.append(
            AutomationReviewPanel::tr("Rename group: %1 to %2").arg(impact.originalGroups.value(it.key()), it.value()));
    for (auto it = structure.removed.cbegin(); it != structure.removed.cend(); ++it)
        lines.append(AutomationReviewPanel::tr("Remove group: %1. Fallback: %2")
                         .arg(impact.originalGroups.value(it.key()), impact.finalGroups.value(*it)));
    if (!structure.groupOrder.isEmpty()) {
        QStringList groups;
        for (auto id : structure.groupOrder)
            groups.append(impact.finalGroups.value(id));
        lines.append(AutomationReviewPanel::tr("Group order: %1").arg(groups.join(", ")));
    }
    if (structure.global())
        lines << impactSummary(impact) << impact.affectedPages.join(", ");
    for (const auto& [page, order] : impact.orders)
        lines.append(
            AutomationReviewPanel::tr("%1: label order (original numbers, + for new): %2").arg(page, order.join(", ")));
    return lines.join('\n');
}
} // namespace

int AutomationReviewModel::rowCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : static_cast<int>(m_review.rows.size());
}

int AutomationReviewModel::columnCount(const QModelIndex& parent) const
{
    return parent.isValid() ? 0 : 4;
}

QVariant AutomationReviewModel::headerData(int section, Qt::Orientation orientation, int role) const
{
    if (orientation != Qt::Horizontal || role != Qt::DisplayRole)
        return {};
    switch (section) {
    case 0:
        return AutomationReviewPanel::tr("Page");
    case 1:
        return AutomationReviewPanel::tr("Label");
    case 2:
        return AutomationReviewPanel::tr("Result");
    case 3:
        return AutomationReviewPanel::tr("Details");
    default:
        return {};
    }
}

QVariant AutomationReviewModel::data(const QModelIndex& index, int role) const
{
    if (!index.isValid() || index.row() >= rowCount())
        return {};
    const auto& row = m_review.rows.at(index.row());
    if (role == Qt::CheckStateRole && m_review.structure.empty() && row.candidate && index.column() == 0)
        return m_checked.at(index.row()) ? Qt::Checked : Qt::Unchecked;
    if (role != Qt::DisplayRole)
        return {};
    if (!row.candidate && !row.diagnostic) {
        if (index.column() == 0)
            return AutomationReviewPanel::tr("Entire plan");
        if (index.column() == 2)
            return AutomationReviewPanel::tr("Groups and order");
        return index.column() == 3 ? (m_review.structure.global() ? impactSummary(m_review.impact)
                                                                  : planDetails(m_review).section('\n', 0, 0))
                                   : QString();
    }
    if (index.column() == 0)
        return row.pageName;
    if (index.column() == 1 && row.ordinal < 0)
        return QStringLiteral("+%1").arg(-row.ordinal);
    if (index.column() == 1)
        return row.ordinal ? QString::number(row.ordinal) : QStringLiteral("+");
    if (row.diagnostic) {
        const auto& d = *row.diagnostic;
        if (index.column() == 2)
            return d.level == "error"     ? AutomationReviewPanel::tr("Error")
                   : d.level == "warning" ? AutomationReviewPanel::tr("Warning")
                                          : AutomationReviewPanel::tr("Info");
        return d.message;
    }
    const auto& change = *row.candidate;
    if (index.column() == 2)
        return !row.before                      ? AutomationReviewPanel::tr("Add")
               : change.deleted.value_or(false) ? AutomationReviewPanel::tr("Delete")
                                                : AutomationReviewPanel::tr("Modify");
    QStringList fields;
    if (change.groupId)
        fields.append(row.targetGroup);
    if (change.position)
        fields.append(QStringLiteral("(%1, %2)").arg(change.position->x()).arg(change.position->y()));
    if (change.text)
        fields.append(change.text->isEmpty() ? AutomationReviewPanel::tr("Empty text") : change.text->left(180));
    else if (change.deleted && row.before)
        fields.append(row.before->text().left(180));
    return fields.join(" / ");
}

QString AutomationReviewModel::detail(int index) const
{
    if (index < 0 || index >= rowCount())
        return {};
    const auto& row = m_review.rows.at(index);
    const auto before = row.before ? row.before->text() : QString();
    const auto plain = [](const QString& text) {
        return QStringLiteral("<div style=\"white-space:pre-wrap\">%1</div>").arg(text.toHtmlEscaped());
    };
    if (!row.candidate && !row.diagnostic)
        return plain(planDetails(m_review));
    if (row.diagnostic)
        return "<b>" + row.diagnostic->code.toHtmlEscaped() + "</b>" + plain(row.diagnostic->message) + "<hr/>" +
               plain(before.left(4096));
    const auto& change = *row.candidate;
    QStringList parts;
    if (change.groupId)
        parts.append((row.before ? row.before->group().toHtmlEscaped() + " &rarr; " : QString()) +
                     row.targetGroup.toHtmlEscaped());
    if (change.position) {
        const auto point = [](QPointF p) { return QStringLiteral("(%1, %2)").arg(p.x()).arg(p.y()); };
        parts.append((row.before ? point(row.before->position()) + " &rarr; " : QString()) + point(*change.position));
    }
    if (change.text || change.deleted.value_or(false)) {
        const auto after = change.text.value_or(QString());
        if (before.isEmpty() && after.isEmpty())
            parts.append(AutomationReviewPanel::tr("Empty text"));
        else if (before.size() + after.size() <= 4096)
            parts.append(
                TextDiffHtmlRenderer::renderInlineDiff(before, after, AutomationReviewPanel::tr("Empty text"), true));
        else
            parts.append(plain(before.left(2048)) + "<hr/>" + plain(after.left(2048)) + "<br/>" +
                         AutomationReviewPanel::tr("Long text preview truncated."));
    }
    return parts.join("<br/>");
}

Qt::ItemFlags AutomationReviewModel::flags(const QModelIndex& index) const
{
    auto flags = QAbstractTableModel::flags(index);
    if (m_review.structure.empty() && index.isValid() && index.column() == 0 && index.row() < m_review.candidateCount)
        flags |= Qt::ItemIsUserCheckable;
    return flags;
}

bool AutomationReviewModel::setData(const QModelIndex& index, const QVariant& value, int role)
{
    if (role != Qt::CheckStateRole || !(flags(index) & Qt::ItemIsUserCheckable))
        return false;
    const bool checked = value.toInt() == Qt::Checked;
    if (checked != m_checked.at(index.row())) {
        m_checked[index.row()] = checked;
        m_count += checked ? 1 : -1;
        emit dataChanged(index, index, {role});
    }
    return true;
}

void AutomationReviewModel::reset(AutomationReview review)
{
    beginResetModel();
    m_review = std::move(review);
    m_checked.fill(true, m_review.candidateCount);
    m_count = static_cast<int>(m_checked.size());
    endResetModel();
}

void AutomationReviewModel::checkAll(bool checked)
{
    if (m_checked.isEmpty() || !m_review.structure.empty())
        return;
    m_checked.fill(checked);
    m_count = checked ? static_cast<int>(m_checked.size()) : 0;
    emit dataChanged(index(0, 0), index(static_cast<int>(m_checked.size()) - 1, 0), {Qt::CheckStateRole});
}

QVector<LabelChange> AutomationReviewModel::checked() const
{
    QVector<LabelChange> changes;
    for (int i = 0; i < m_checked.size(); ++i)
        if (m_checked.at(i) && m_review.rows.at(i).candidate)
            changes.append(*m_review.rows.at(i).candidate);
    return changes;
}

AutomationReviewPanel::AutomationReviewPanel(QWidget* parent)
    : QDockWidget(tr("Automation results"), parent), m_table(new QTableView(this)), m_summary(new QLabel(this)),
      m_detail(new QTextBrowser(this)), m_apply(new QPushButton(this)), m_toggle(new QPushButton(this)),
      m_discard(new QPushButton(tr("Dismiss"), this))
{
    setObjectName("automationResults");
    auto* body = new QWidget(this);
    auto* layout = new QVBoxLayout(body);
    auto* split = new QSplitter(Qt::Horizontal, body);
    split->addWidget(m_table);
    split->addWidget(m_detail);
    split->setStretchFactor(0, 3);
    split->setStretchFactor(1, 2);
    m_table->setModel(&m_model);
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setWordWrap(false);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->hide();
    m_table->horizontalHeader()->setStretchLastSection(true);
    m_table->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    m_table->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    m_table->setColumnWidth(0, 165);
    m_detail->setOpenLinks(false);
    layout->addWidget(split, 1);
    auto* actions = new QHBoxLayout;
    m_summary->setWordWrap(true);
    m_summary->setTextFormat(Qt::PlainText);
    m_apply->setObjectName("automationApply");
    m_apply->setIcon(workspaceui::icon("check", palette()));
    m_discard->setIcon(workspaceui::icon("x", palette()));
    actions->addWidget(m_summary, 1);
    actions->addWidget(m_toggle);
    actions->addWidget(m_discard);
    actions->addWidget(m_apply);
    layout->addLayout(actions);
    setWidget(body);
    connect(m_apply, &QPushButton::clicked, this, &AutomationReviewPanel::applyRequested);
    connect(m_discard, &QPushButton::clicked, this, &AutomationReviewPanel::discardRequested);
    connect(m_toggle, &QPushButton::clicked, this,
            [this] { m_model.checkAll(m_model.checkedCount() != m_model.review().candidateCount); });
    connect(&m_model, &QAbstractItemModel::dataChanged, this, &AutomationReviewPanel::updateActions);
    connect(m_table->selectionModel(), &QItemSelectionModel::currentRowChanged, this,
            [this](const QModelIndex& current) { m_detail->setHtml(m_model.detail(current.row())); });
    const auto locate = [this](const QModelIndex& current) { emit locateRequested(current.row()); };
    connect(m_table, &QTableView::doubleClicked, this, locate);
    workspaceui::onTableReturn(m_table, locate);
}

AutomationReviewPanel::~AutomationReviewPanel()
{
    disconnect(m_table->selectionModel(), nullptr, this, nullptr);
    disconnect(m_table, nullptr, this, nullptr);
    disconnect(m_apply, nullptr, this, nullptr);
    disconnect(m_toggle, nullptr, this, nullptr);
    disconnect(m_discard, nullptr, this, nullptr);
    m_table->setModel(nullptr);
}

void AutomationReviewPanel::present(const QString& name, AutomationReview review)
{
    m_error.clear();
    setWindowTitle(tr("Automation results") + ": " + name);
    m_model.reset(std::move(review));
    toggleViewAction()->setEnabled(true);
    updateActions();
    m_table->setCurrentIndex(m_model.index(0, 0));
    show();
    raise();
}

void AutomationReviewPanel::clear()
{
    hide();
    m_model.reset({});
    toggleViewAction()->setEnabled(false);
    m_detail->clear();
}

void AutomationReviewPanel::failed(const QString& message)
{
    m_error = message;
    updateActions();
}

bool AutomationReviewPanel::confirmGlobalChanges()
{
    QMessageBox confirm(QMessageBox::Warning, tr("Project-wide group changes"),
                        tr("Apply these group changes to the entire project?"), QMessageBox::Yes | QMessageBox::No,
                        this);
    confirm.setDefaultButton(QMessageBox::No);
    confirm.setTextFormat(Qt::PlainText);
    confirm.setInformativeText(impactSummary(review().impact));
    confirm.setDetailedText(planDetails(review()));
    return confirm.exec() == QMessageBox::Yes;
}

void AutomationReviewPanel::updateActions()
{
    const auto count = m_model.review().candidateCount;
    m_summary->setText(
        m_error.isEmpty() ? tr("Changes: %1    Diagnostics: %2").arg(count).arg(m_model.rowCount() - count) : m_error);
    const auto atomic = !review().structure.empty();
    if (atomic && m_error.isEmpty())
        m_summary->setText(review().structure.global() ? impactSummary(review().impact) : tr("Groups and order"));
    m_toggle->setVisible(!atomic && count > 0);
    m_apply->setVisible(count > 0);
    m_apply->setEnabled(m_model.checkedCount() > 0 && m_error.isEmpty());
    m_apply->setText(atomic ? tr("Apply entire plan") : tr("Apply checked (%1)").arg(m_model.checkedCount()));
    m_discard->setText(count ? tr("Discard") : tr("Dismiss"));
    m_toggle->setText(m_model.checkedCount() == count ? tr("Clear selection") : tr("Select all"));
}
