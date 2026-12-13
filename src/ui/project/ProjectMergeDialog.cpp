#include "ui/project/ProjectMergeDialog.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QDir>
#include <QFileInfo>
#include <QPushButton>
#include <QToolButton>
#include <algorithm>

#include "ui/project/MergeCandidatePreview.h"
#include "ui/widgets/DialogWindowUtils.h"

#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QListWidget>
#include <QScopedValueRollback>
#include <QSplitter>
#include <QVBoxLayout>

ProjectMergeDialog::ProjectMergeDialog(labelqt::services::ProjectMergePlan mergePlan,
                                       labelqt::core::AppPreferences preferences, QWidget* parent)
    : QDialog(parent), m_mergePlan(std::move(mergePlan)), m_preferences(std::move(preferences))
{
    m_selectedCandidateIndexes.resize(m_mergePlan.conflicts.size());
    m_conflictViewStates.resize(m_mergePlan.conflicts.size());
    for (int i = 0; i < m_selectedCandidateIndexes.size(); ++i)
        m_selectedCandidateIndexes[i] = m_mergePlan.conflicts.at(i).selectedCandidateIndex;
    buildUi();
}

ProjectMergeDialog::~ProjectMergeDialog()
{
    stopPreviews();
    for (QObject* child : findChildren<QObject*>())
        disconnect(child, nullptr, this, nullptr);
}

QVector<int> ProjectMergeDialog::selectedCandidateIndexes() const
{
    return m_selectedCandidateIndexes;
}

bool ProjectMergeDialog::shouldOpenMergedProjectAfterSave() const noexcept
{
    return m_openMergedProjectCheckBox == nullptr || m_openMergedProjectCheckBox->isChecked();
}

void ProjectMergeDialog::setShouldOpenMergedProjectAfterSave(bool shouldOpen)
{
    if (m_openMergedProjectCheckBox != nullptr)
        m_openMergedProjectCheckBox->setChecked(shouldOpen);
}

void ProjectMergeDialog::done(int result)
{
    if (result == QDialog::Accepted && m_confirmed.size() != m_mergePlan.conflicts.size())
        return;
    stopPreviews();
    QDialog::done(result);
}

void ProjectMergeDialog::buildUi()
{
    setWindowTitle(tr("Merge Projects"));
    labelqt::ui::configureLargeDialogWindow(*this, QSize(1100, 760));

    auto* rootLayout = new QVBoxLayout(this);
    m_summaryLabel = new QLabel(this);
    m_summaryLabel->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
    auto* top = new QHBoxLayout;
    auto* conflicts = new QLabel(tr("Conflicting pages"), this);
    auto heading = conflicts->font();
    heading.setBold(true);
    conflicts->setFont(heading);
    top->addWidget(conflicts);
    top->addStretch();
    top->addWidget(m_summaryLabel);
    rootLayout->addLayout(top);
    rootLayout->addWidget(workspaceui::divider(this, Qt::Horizontal));

    auto* splitter = new QSplitter(Qt::Horizontal, this);
    m_conflictList = new QListWidget(splitter);
    m_conflictList->setObjectName(QStringLiteral("mergeConflicts"));
    m_conflictList->setMinimumWidth(155);
    m_conflictList->setTextElideMode(Qt::ElideMiddle);
    m_conflictList->setFrameShape(QFrame::NoFrame);
    m_conflictList->setSpacing(2);
    auto* content = new QWidget(splitter);
    auto* contentLayout = new QVBoxLayout(content);
    auto* sourceRow = new QHBoxLayout;
    m_conflictTitle = new workspaceui::Caption(content);
    m_conflictTitle->setFont(heading);
    m_conflictTitle->setTextFormat(Qt::PlainText);
    sourceRow->addWidget(m_conflictTitle, 1);
    sourceRow->addWidget(new QLabel(tr("Use source"), content));
    m_sourceChoice = new QComboBox(content);
    m_sourceChoice->setObjectName(QStringLiteral("mergeSourceChoice"));
    m_sourceChoice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_sourceChoice->setMinimumContentsLength(12);
    m_conflictTitle->setBuddy(m_sourceChoice);
    sourceRow->addWidget(m_sourceChoice, 2);
    m_next = workspaceui::tool(content, "chevron-right", tr("Next unconfirmed"), true);
    m_next->setObjectName("nextMergeConflict");
    sourceRow->addWidget(m_next);
    connect(m_next, &QToolButton::clicked, this, &ProjectMergeDialog::showNextUnconfirmed);
    contentLayout->addLayout(sourceRow);
    contentLayout->addWidget(workspaceui::divider(content, Qt::Horizontal));

    auto* previewsLayout = new QHBoxLayout;
    for (std::size_t slot = 0; slot < 2; ++slot) {
        auto* column = new QVBoxLayout;
        auto* choice = new QComboBox(content);
        choice->setObjectName(QStringLiteral("mergePreviewChoice%1").arg(slot));
        choice->setToolTip(tr("Preview candidate"));
        choice->setAccessibleName(tr("Preview candidate"));
        choice->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        choice->setMinimumContentsLength(8);
        m_candidateChoices[slot] = choice;
        auto* header = new QHBoxLayout;
        auto* use = workspaceui::tool(content, "check", slot == 0 ? tr("Use A") : tr("Use B"), true);
        use->hide();
        use->setObjectName(QStringLiteral("useMergeCandidate%1").arg(slot));
        auto* side = new QLabel(slot == 0 ? QStringLiteral("A") : QStringLiteral("B"), content);
        side->setFont(heading);
        header->addWidget(side);
        header->addWidget(choice, 1);
        m_use[slot] = use;
        use->setCheckable(true);
        column->addLayout(header);
        connect(use, &QToolButton::clicked, this, [this, choice] {
            if (choice->currentIndex() < 0)
                return;
            if (choice->currentIndex() == m_sourceChoice->currentIndex())
                selectCandidate(m_currentConflict, choice->currentIndex());
            else
                m_sourceChoice->setCurrentIndex(choice->currentIndex());
        });
        connect(choice, &QComboBox::currentIndexChanged, use, [use](int index) { use->setVisible(index >= 0); });
        auto* preview = new MergeCandidatePreview(m_preferences, m_mergePlan.mergedProject.groups(), content);
        m_previews[slot] = preview;
        column->addWidget(preview, 1);
        auto* excerpt = new workspaceui::Caption(content);
        m_excerpt[slot] = excerpt;
        column->addWidget(excerpt);
        column->addWidget(use, 0, Qt::AlignHCenter);
        connect(preview, &MergeCandidatePreview::labelActivated, this, [this, slot](int row) {
            if (m_currentConflict < 0)
                return;
            const auto& candidates = m_mergePlan.conflicts.at(m_currentConflict).candidates;
            const int candidate = m_candidateChoices[slot]->currentIndex();
            if (candidate < 0 || candidate >= candidates.size())
                return;
            const auto& labels = candidates.at(candidate).image.labels;
            if (row >= 0 && row < labels.size()) {
                const auto& label = labels.at(row);
                m_excerpt[slot]->setText(label.group() + QStringLiteral("    ") + label.text());
                m_excerpt[slot]->setToolTip(label.text().toHtmlEscaped());
            }
        });
        previewsLayout->addLayout(column, 1);
        connect(choice, &QComboBox::currentIndexChanged, this,
                [this, slot](int candidateIndex) { displayCandidate(slot, candidateIndex); });
        connect(preview, &MergeCandidatePreview::viewportStateChanged, this,
                [this, slot](int zoom, QPointF center) { syncCandidateCanvasViews(slot, zoom, center); });
    }
    contentLayout->addLayout(previewsLayout, 1);
    splitter->setStretchFactor(0, 0);
    splitter->setStretchFactor(1, 1);
    splitter->setSizes({220, 850});
    rootLayout->addWidget(splitter, 1);

    populateConflictList();
    connect(m_conflictList, &QListWidget::currentRowChanged, this, &ProjectMergeDialog::displayConflict);
    connect(m_sourceChoice, &QComboBox::activated, this, [this](int index) {
        if (!m_confirmed.contains(m_currentConflict))
            selectCandidate(m_currentConflict, index);
    });
    connect(m_sourceChoice, &QComboBox::currentIndexChanged, this,
            [this](int candidateIndex) { selectCandidate(m_currentConflict, candidateIndex); });
    if (m_conflictList->count() > 0)
        m_conflictList->setCurrentRow(0);
    else
        displayConflict(-1);

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    m_openMergedProjectCheckBox = new QCheckBox(tr("Open merged project after saving"), this);
    m_continue = buttons->button(QDialogButtonBox::Ok);
    m_continue->setText(tr("Continue to page order"));
    auto* footer = new QHBoxLayout;
    footer->addWidget(m_openMergedProjectCheckBox);
    footer->addStretch();
    footer->addWidget(buttons);
    rootLayout->addLayout(footer);
    updateSummary();
}

void ProjectMergeDialog::populateConflictList()
{
    for (const auto& conflict : std::as_const(m_mergePlan.conflicts)) {
        auto* item = new QListWidgetItem;
        item->setToolTip(conflict.imageName);
        m_conflictList->addItem(item);
        updateChoice(m_conflictList->count() - 1);
    }
}

void ProjectMergeDialog::displayConflict(int conflictIndex)
{
    if (m_isClosing)
        return;
    {
        const QScopedValueRollback updating(m_isUpdating, true);
        m_currentConflict = conflictIndex;
        m_sourceChoice->clear();
        for (std::size_t slot = 0; slot < 2; ++slot) {
            m_previews[slot]->clear();
            m_candidateChoices[slot]->clear();
        }
        const bool valid = conflictIndex >= 0 && conflictIndex < m_mergePlan.conflicts.size();
        m_sourceChoice->setEnabled(valid);
        m_conflictTitle->clear();
        if (!valid)
            return;

        const auto& conflict = m_mergePlan.conflicts.at(conflictIndex);
        m_conflictTitle->setText(conflict.imageName);
        m_conflictTitle->setToolTip(conflict.imageName);
        for (const auto& candidate : conflict.candidates) {
            const QFileInfo file(candidate.projectPath);
            const auto source = file.dir().dirName() + "/" + file.fileName();
            const QString title = tr("%1 - %n label(s)", nullptr, candidate.labelCount).arg(source);
            for (QComboBox* choice : {m_sourceChoice, m_candidateChoices[0], m_candidateChoices[1]}) {
                choice->addItem(title);
                choice->setItemData(choice->count() - 1, candidate.projectPath, Qt::ToolTipRole);
            }
        }
        const int selected = m_selectedCandidateIndexes.at(conflictIndex);
        m_sourceChoice->setCurrentIndex(selected);
        auto& state = m_conflictViewStates[conflictIndex];
        if (state.candidates[0] < 0) {
            state.candidates[0] = selected >= 0 && selected < conflict.candidates.size() ? selected : 0;
            state.candidates[1] = conflict.candidates.size() > 1 ? (state.candidates[0] == 0 ? 1 : 0) : -1;
        }
        for (std::size_t slot = 0; slot < 2; ++slot) {
            m_candidateChoices[slot]->setCurrentIndex(state.candidates[slot]);
            m_candidateChoices[slot]->setVisible(slot == 0 || conflict.candidates.size() > 1);
            m_previews[slot]->setVisible(slot == 0 || conflict.candidates.size() > 1);
            m_previews[slot]->restoreView(state.zoomPercent, state.normalizedCenter);
        }
    }
    for (std::size_t slot = 0; slot < 2; ++slot)
        displayCandidate(slot, m_candidateChoices[slot]->currentIndex());
}

void ProjectMergeDialog::displayCandidate(std::size_t slot, int candidateIndex)
{
    if (m_isUpdating || m_isClosing || m_currentConflict < 0 || m_currentConflict >= m_mergePlan.conflicts.size())
        return;
    const auto& candidates = m_mergePlan.conflicts.at(m_currentConflict).candidates;
    auto& state = m_conflictViewStates[m_currentConflict];
    state.candidates[slot] = candidateIndex;
    if (candidateIndex < 0 || candidateIndex >= candidates.size()) {
        m_previews[slot]->clear();
        return;
    }
    m_previews[slot]->restoreView(state.zoomPercent, state.normalizedCenter);
    const auto& image = candidates.at(candidateIndex).image;
    m_previews[slot]->setCandidate(image);
    const auto first = std::ranges::find_if(image.labels, [](const auto& label) { return !label.isDeleted(); });
    m_excerpt[slot]->setText(first == image.labels.end() ? QString()
                                                         : first->group() + QStringLiteral("    ") + first->text());
    m_excerpt[slot]->setToolTip(m_excerpt[slot]->text().toHtmlEscaped());
    updateChoice(m_currentConflict);
}

void ProjectMergeDialog::updateSummary()
{
    const int pageCount = static_cast<int>(m_mergePlan.mergedProject.images().size());
    const int conflictCount = static_cast<int>(m_mergePlan.conflicts.size());
    const int pending = conflictCount - static_cast<int>(m_confirmed.size());
    m_summaryLabel->setText(tr("Automatic: %1    Confirmed: %2    Unconfirmed: %3")
                                .arg(pageCount - conflictCount)
                                .arg(m_confirmed.size())
                                .arg(pending));
    m_next->setEnabled(pending > 0);
    m_continue->setEnabled(pending == 0);
}

void ProjectMergeDialog::updateChoice(int conflictIndex)
{
    const auto& conflict = m_mergePlan.conflicts.at(conflictIndex);
    const int selected = m_selectedCandidateIndexes.at(conflictIndex);
    const bool confirmed = m_confirmed.contains(conflictIndex);
    auto* item = m_conflictList->item(conflictIndex);
    const auto name =
        confirmed ? QFileInfo(conflict.candidates.at(selected).projectPath).fileName() : tr("Unconfirmed");
    item->setText(conflict.imageName + '\n' + name);
    item->setIcon(workspaceui::icon(confirmed ? "check" : "ellipsis", palette()));
    item->setSizeHint({0, fontMetrics().height() * 2 + 16});
    if (conflictIndex == m_currentConflict) {
        for (size_t slot = 0; slot < m_use.size(); ++slot)
            m_use[slot]->setChecked(confirmed && m_candidateChoices[slot]->currentIndex() == selected);
    }
}

void ProjectMergeDialog::showNextUnconfirmed()
{
    const int count = m_conflictList->count();
    for (int step = 1; step <= count; ++step) {
        const int row = (m_currentConflict + step) % count;
        if (!m_confirmed.contains(row)) {
            m_conflictList->setCurrentRow(row);
            return;
        }
    }
}

void ProjectMergeDialog::selectCandidate(int conflictIndex, int candidateIndex)
{
    if (m_isUpdating || m_isClosing || conflictIndex < 0 || conflictIndex >= m_selectedCandidateIndexes.size() ||
        candidateIndex < 0 || candidateIndex >= m_mergePlan.conflicts.at(conflictIndex).candidates.size())
        return;
    m_selectedCandidateIndexes[conflictIndex] = candidateIndex;
    m_confirmed.insert(conflictIndex);
    updateChoice(conflictIndex);
    updateSummary();
}

void ProjectMergeDialog::syncCandidateCanvasViews(std::size_t sourceSlot, int zoomPercent, QPointF normalizedCenter)
{
    if (m_isUpdating || m_isClosing || m_currentConflict < 0 || m_currentConflict >= m_conflictViewStates.size())
        return;
    const QScopedValueRollback updating(m_isUpdating, true);
    auto& state = m_conflictViewStates[m_currentConflict];
    state.zoomPercent = zoomPercent;
    state.normalizedCenter = normalizedCenter;
    m_previews[1 - sourceSlot]->restoreView(zoomPercent, normalizedCenter);
}

void ProjectMergeDialog::stopPreviews()
{
    m_isClosing = true;
    for (auto& preview : m_previews) {
        if (preview) {
            disconnect(preview, nullptr, this, nullptr);
            preview->stop();
        }
        preview.clear();
    }
}
