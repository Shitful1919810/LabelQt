#include "ReviewPairingDialog.h"
#include "PairingPicker.h"
#include "services/imagereview/ImageReviewSession.h"
#include "ui/widgets/DialogWindowUtils.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QButtonGroup>
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLineEdit>
#include <QListView>
#include <QPushButton>
#include <QShortcut>
#include <QSplitter>
#include <QTabBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace {
using namespace pairingui;
class Preview final : public QLabel {
public:
    explicit Preview(QWidget* parent) : QLabel(parent)
    {
        setAlignment(Qt::AlignCenter);
        setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    }
    void showPage(const labelqt::services::ReviewPage* page)
    {
        m_image = {};
        clear();
        setText(!page ? QCoreApplication::translate("Pairing", "Unpaired") : QString{});
        m_loader.request(page, {1024, 1440}, [this](const QString&, const QImage& image) {
            m_image = QPixmap::fromImage(image);
            if (m_image.isNull())
                setText(QCoreApplication::translate("Pairing", "Unreadable"));
            else
                fit();
        });
        if (page && (page->digest.isEmpty() || page->size.isEmpty()))
            setText(QCoreApplication::translate("Pairing", "Unreadable"));
    }

private:
    void fit()
    {
        if (!m_image.isNull())
            setPixmap(m_image.scaled(size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
    }
    void resizeEvent(QResizeEvent* e) override
    {
        QLabel::resizeEvent(e);
        fit();
    }
    QPixmap m_image;
    ReviewPreviewLoader m_loader;
};

class Editor final : public QDialog {
public:
    Editor(QWidget* parent, Draft& draft, int initial)
        : QDialog(parent), d(draft), model(d, Pages::Pairs, this), table(model, this), focus(initial)
    {
        setWindowTitle(QCoreApplication::translate("Pairing", "Adjust pairing"));
        labelqt::ui::configureLargeDialogWindow(*this, {1180, 760}, false);
        auto* layout = new QVBoxLayout(this);
        auto* tools = new QHBoxLayout;
        layout->addLayout(tools);
        auto tool = [&](QString icon, QString text, bool caption = true) {
            auto* button = workspaceui::tool(this, icon, text, caption);
            tools->addWidget(button);
            return button;
        };
        auto* thumbnails = tool("layout-grid", QCoreApplication::translate("Pairing", "Thumbnails"));
        auto* list = tool("list", QCoreApplication::translate("Pairing", "List"));
        auto* modes = new QButtonGroup(this);
        for (auto* button : {thumbnails, list}) {
            modes->addButton(button);
            button->setCheckable(true);
        }
        connect(thumbnails, &QToolButton::toggled, this, [this](bool on) {
            model.thumbnails = on;
            table.setIconSize(on ? QSize(70, 88) : QSize(18, 18));
            table.verticalHeader()->setDefaultSectionSize(on ? 100 : std::max(34, fontMetrics().height() + 12));
            table.scrollTo(table.currentIndex());
        });
        thumbnails->setChecked(true);
        tools->addWidget(workspaceui::divider(this));
        undo = tool("undo-2", QCoreApplication::translate("Pairing", "Undo"), false);
        redo = tool("redo-2", QCoreApplication::translate("Pairing", "Redo"), false);
        undo->setShortcut(QKeySequence::Undo);
        redo->setShortcut(QKeySequence::Redo);
        tools->addWidget(workspaceui::divider(this));
        auto* match = tool("link-2", QCoreApplication::translate("Pairing", "Match filenames"));
        match->setToolTip(QCoreApplication::translate("Pairing", "Fill empty slots only"));
        sequence = tool("files", QCoreApplication::translate("Pairing", "Pair in order"));
        detach = tool("unlink-2", QCoreApplication::translate("Pairing", "Unpair"));
        detach->setShortcut(QKeySequence::Delete);
        pin = tool("map-pin", QCoreApplication::translate("Pairing", "Pin"));
        tools->addStretch();
        search.setPlaceholderText(QCoreApplication::translate("Pairing", "Page number or filename"));
        search.setClearButtonEnabled(true);
        search.setMaximumWidth(320);
        tools->addWidget(&search, 1);
        auto* split = new QSplitter;
        layout->addWidget(split, 1);
        auto* left = new QWidget;
        auto* pane = new QVBoxLayout(left);
        pane->setContentsMargins(0, 0, 4, 0);
        filter.addTab(QCoreApplication::translate("Pairing", "All"));
        filter.addTab(QCoreApplication::translate("Pairing", "Unpaired"));
        filter.addTab(QCoreApplication::translate("Pairing", "Changed"));
        pane->addWidget(&filter);
        pane->addWidget(&table, 1);
        table.setObjectName("pairingTable");
        extras = new QToolButton;
        extras->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        extras->setAutoRaise(true);
        extras->setCheckable(true);
        extras->setChecked(true);
        extras->setArrowType(Qt::DownArrow);
        pane->addWidget(extras);
        tray = new QListView;
        trayModel = new Pages(d, Pages::Results, tray);
        tray->setModel(trayModel);
        tray->setViewMode(QListView::IconMode);
        tray->setMovement(QListView::Static);
        tray->setWrapping(false);
        tray->setUniformItemSizes(true);
        tray->setTextElideMode(Qt::ElideMiddle);
        tray->setHorizontalScrollMode(QListView::ScrollPerPixel);
        tray->setIconSize({66, 84});
        tray->setGridSize({128, 112});
        tray->setFixedHeight(138);
        pane->addWidget(tray);
        connect(extras, &QToolButton::toggled, this, [this](bool on) {
            extras->setArrowType(on ? Qt::DownArrow : Qt::RightArrow);
            tray->setVisible(on && extras->isVisible());
        });
        connect(tray, &QListView::clicked, this, [this](const QModelIndex& idx) {
            const auto b = trayModel->sourceRow(idx.row());
            const auto pos = std::ranges::find(d.rows(), b, &labelqt::core::ReviewRow::b);
            if (pos != d.rows().end()) {
                locate(static_cast<int>(pos - d.rows().begin()));
                pick(false);
            }
        });
        split->addWidget(left);
        auto* right = new QWidget;
        auto* side = new QVBoxLayout(right);
        side->setContentsMargins(8, 0, 0, 0);
        heading.setFont(filter.font());
        side->addWidget(&heading);
        auto* cards = new QHBoxLayout;
        side->addLayout(cards, 1);
        for (int i : {0, 1}) {
            auto* col = new QVBoxLayout;
            cards->addLayout(col, 1);
            labels[i] = new workspaceui::Caption(this);
            col->addWidget(labels[i]);
            images[i] = new Preview(this);
            col->addWidget(images[i], 1);
        }
        auto* actions = new QHBoxLayout;
        choose = new QPushButton;
        range = new QPushButton(sequence->text());
        for (auto* button : {choose, range}) {
            button->setAutoDefault(false);
            actions->addWidget(button, 1);
        }
        side->addLayout(actions);
        changes.setTextFormat(Qt::PlainText);
        changes.setWordWrap(true);
        changes.setMinimumHeight(3 * fontMetrics().height());
        changes.setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        side->addWidget(&changes);
        split->addWidget(right);
        split->setSizes({660, 520});
        auto* bottom = new QHBoxLayout;
        layout->addLayout(bottom);
        bottom->addWidget(&summary, 1);
        auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
        apply =
            buttons->addButton(QCoreApplication::translate("Pairing", "Apply changes"), QDialogButtonBox::AcceptRole);
        bottom->addWidget(buttons);
        connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
        connect(buttons, &QDialogButtonBox::accepted, this, [this] {
            if (d.apply(focus))
                accept();
        });
        connect(&d, &Draft::invalidated, this, &QDialog::reject);
        connect(&d, &Draft::changed, this, &Editor::refresh);
        connect(&filter, &QTabBar::currentChanged, this, &Editor::refresh);
        connect(&search, &QLineEdit::textChanged, this, &Editor::refresh);
        connect(table.selectionModel(), &QItemSelectionModel::currentChanged, this, [this](QModelIndex i) {
            if (i.isValid()) {
                focus = model.sourceRow(i.row());
                inspect();
            }
        });
        connect(table.selectionModel(), &QItemSelectionModel::selectionChanged, this, &Editor::updateTools);
        connect(undo, &QToolButton::clicked, &d, &Draft::undo);
        connect(redo, &QToolButton::clicked, &d, &Draft::redo);
        connect(match, &QToolButton::clicked, &d, &Draft::matchNames);
        connect(detach, &QToolButton::clicked, this, [this] { d.detach(selection()); });
        connect(pin, &QToolButton::clicked, this, [this] { d.pin(selection(), !allPinned()); });
        connect(sequence, &QToolButton::clicked, this, [this] { pick(true); });
        connect(range, &QPushButton::clicked, sequence, &QToolButton::click);
        connect(choose, &QPushButton::clicked, this, [this] { pick(false); });
        connect(&table, &QTableView::doubleClicked, choose, &QPushButton::click);
        connect(&table, &QTableView::clicked, this, [this](const QModelIndex& idx) {
            const auto row = d.rows().value(model.sourceRow(idx.row()));
            if ((idx.column() == 2 && row.b < 0) || (idx.column() == 0 && row.a < 0))
                pick(false);
        });
        table.moveResult = [this](int from, int to) {
            const int b = d.rows().value(from).b;
            if (replacePage(this, d, to, b))
                locate(to);
        };
        refresh();
    }

private:
    QList<int> selection() const
    {
        QList<int> result;
        for (const auto& index : table.selectionModel()->selectedRows())
            result.append(model.sourceRow(index.row()));
        return result;
    }
    bool allPinned() const
    {
        const auto ids = selection();
        return !ids.isEmpty() && std::ranges::all_of(ids, [this](int i) {
            return d.rows().value(i).basis == labelqt::core::MatchBasis::Manual;
        });
    }
    void updateTools()
    {
        bool any = false, free = false;
        for (int i : selection()) {
            const auto r = d.rows().value(i);
            if (r.a < 0 || r.b < 0)
                continue;
            any = true;
            free |= r.basis != labelqt::core::MatchBasis::Manual;
        }
        pin->setEnabled(any);
        pin->setText(allPinned() ? QCoreApplication::translate("Pairing", "Unpin")
                                 : QCoreApplication::translate("Pairing", "Pin"));
        pin->setToolTip(pin->text());
        detach->setEnabled(free);
    }
    void pick(bool batch)
    {
        if (!choose->isEnabled())
            return;
        const int to = choosePage(this, d, focus, batch);
        if (to >= 0)
            locate(to);
    }
    void locate(int to)
    {
        filter.setCurrentIndex(0);
        search.clear();
        focus = to;
        refresh();
    }
    void refresh()
    {
        const auto spares = d.candidates(false, 0, 1, search.text());
        extras->setVisible(!spares.isEmpty());
        extras->setText(QCoreApplication::translate("Pairing", "Unpaired results: %1").arg(spares.size()));
        trayModel->showRows(spares);
        tray->setVisible(!spares.isEmpty() && extras->isChecked());
        const auto rows = d.filtered(filter.currentIndex(), search.text());
        model.showRows(rows);
        if (!rows.isEmpty()) {
            const auto idx = model.index(std::max(0, model.position(focus)), 0);
            table.setCurrentIndex(idx);
            table.scrollTo(idx, QAbstractItemView::EnsureVisible);
        }
        else
            inspect();
        undo->setEnabled(d.canUndo());
        redo->setEnabled(d.canRedo());
        apply->setEnabled(d.dirty());
        summary.setText(QCoreApplication::translate("Pairing", "Paired %1    No result %2    No original %3")
                            .arg(d.paired())
                            .arg(d.missingB())
                            .arg(d.missingA()));
        if (d.approvalsLost())
            summary.setText(summary.text() + "    " +
                            QCoreApplication::translate("Pairing", "Passes reset: %1").arg(d.approvalsLost()));
        updateTools();
    }
    void inspect()
    {
        const bool valid = table.currentIndex().isValid();
        const auto row = d.rows().value(valid ? focus : -1);
        const bool fixed = row.basis == labelqt::core::MatchBasis::Manual;
        heading.setText(valid ? QCoreApplication::translate("Pairing", "Page %1").arg(focus + 1)
                              : QCoreApplication::translate("Pairing", "No matches"));
        for (int i : {0, 1}) {
            const int id = i ? row.b : row.a;
            labels[i]->setText((i ? "B   " : "A   ") + d.name(!i, id));
            images[i]->showPage(d.page(!i, id));
        }
        choose->setEnabled(valid && !fixed);
        sequence->setEnabled(valid && !fixed);
        range->setEnabled(valid && !fixed);
        choose->setText(row.a < 0 ? QCoreApplication::translate("Pairing", "Choose original")
                                  : QCoreApplication::translate("Pairing", "Choose result"));
        QStringList lines;
        if (!d.notice().isEmpty())
            lines << d.notice();
        if (fixed)
            lines << QCoreApplication::translate("Pairing", "Unpin this pair before changing it.");
        if (valid && d.modified(focus) && row.a >= 0 && row.b >= 0) {
            const auto before = d.name(false, d.info(focus)["before"].toInt());
            if (before != d.name(false, row.b))
                lines << QCoreApplication::translate("Pairing", "Changed") + ": " + (before.isEmpty() ? "–" : before) +
                             " → " + d.name(false, row.b);
        }
        for (const auto i : d.filtered(2, {})) {
            if (lines.size() >= 3)
                break;
            const auto r = d.rows().at(i);
            if (r.a < 0)
                lines << QCoreApplication::translate("Pairing", "No original: %1").arg(d.name(false, r.b));
            else if (r.b < 0)
                lines << QCoreApplication::translate("Pairing", "No result: %1").arg(d.name(true, r.a));
        }
        changes.setText(lines.join('\n'));
    }
    Draft& d;
    Pages model;
    Table table;
    int focus;
    QLineEdit search;
    QToolButton* extras;
    QListView* tray;
    Pages* trayModel;
    QTabBar filter;
    QLabel heading, changes, summary;
    workspaceui::Caption* labels[2]{};
    Preview* images[2]{};
    QToolButton *undo, *redo, *pin, *detach, *sequence;
    QPushButton *choose, *apply, *range;
};
} // namespace

void showReviewPairing(QWidget* parent, labelqt::services::ImageReviewSession& session)
{
    auto& draft = *session.pairing();
    draft.begin();
    if (draft.rows().isEmpty())
        return;
    Editor dialog(parent, draft, session.index());
    dialog.exec();
    draft.discard();
}
