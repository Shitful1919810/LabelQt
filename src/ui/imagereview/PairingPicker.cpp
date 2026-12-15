#include "PairingPicker.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QLabel>
#include <QLineEdit>
#include <QListView>
#include <QMessageBox>
#include <QPushButton>
#include <QSpinBox>
#include <QTabBar>
#include <QVBoxLayout>

namespace pairingui {
namespace {
QString conflict(int owner)
{
    return QCoreApplication::translate("Pairing", "This result is paired with original %1.").arg(owner + 1);
}
} // namespace
bool replacePage(QWidget* parent, Draft& draft, int a, int b)
{
    const int old = draft.owner(b);
    const int prior = draft.rows().value(a).b;
    if (old == a)
        return false;
    bool swap = false;
    if (old >= 0) {
        QMessageBox box(QMessageBox::Question, QCoreApplication::translate("Pairing", "Change pairing"), conflict(old),
                        QMessageBox::Cancel, parent);
        box.setInformativeText(
            QCoreApplication::translate("Pairing", "Replacing leaves original %1 without a result.").arg(old + 1));
        auto* replace =
            box.addButton(QCoreApplication::translate("Pairing", "Replace only"), QMessageBox::DestructiveRole);
        auto* exchange =
            prior >= 0 ? box.addButton(QCoreApplication::translate("Pairing", "Swap results"), QMessageBox::AcceptRole)
                       : nullptr;
        box.exec();
        swap = exchange && box.clickedButton() == exchange;
        if (!swap && box.clickedButton() != replace)
            return false;
    }
    return draft.pair(a, b, 1, swap);
}

int choosePage(QWidget* parent, Draft& draft, int index, bool sequence)
{
    const auto row = draft.rows().value(index);
    const bool original = row.a < 0;
    const int around = original ? row.b : row.b >= 0 ? row.b : row.a;
    QDialog picker(parent);
    picker.setWindowTitle(sequence   ? QCoreApplication::translate("Pairing", "Pair in order")
                          : original ? QCoreApplication::translate("Pairing", "Choose original")
                                     : QCoreApplication::translate("Pairing", "Choose result"));
    auto* layout = new QVBoxLayout(&picker);
    auto* lookup = new QLineEdit;
    lookup->setClearButtonEnabled(true);
    lookup->setPlaceholderText(QCoreApplication::translate("Pairing", "Page number or filename"));
    auto* tabs = new QTabBar;
    tabs->addTab(QCoreApplication::translate("Pairing", "Nearby"));
    tabs->addTab(QCoreApplication::translate("Pairing", "Unpaired"));
    tabs->addTab(QCoreApplication::translate("Pairing", "All"));
    auto* tools = new QHBoxLayout;
    tools->addWidget(tabs);
    tools->addWidget(lookup, 1);
    layout->addLayout(tools);
    auto* grid = new QListView;
    auto* model = new Pages(draft, original ? Pages::Originals : Pages::Results, grid);
    grid->setModel(model);
    grid->setViewMode(QListView::IconMode);
    grid->setMovement(QListView::Static);
    grid->setResizeMode(QListView::Adjust);
    grid->setUniformItemSizes(true);
    grid->setGridSize({150, 192});
    grid->setIconSize({120, 150});
    grid->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(grid, 1);
    auto* caption = new QLabel;
    caption->setTextFormat(Qt::PlainText);
    caption->setWordWrap(true);
    layout->addWidget(caption);
    auto* count = new QSpinBox;
    count->setRange(1, 1);
    count->setPrefix(QCoreApplication::translate("Pairing", "Pairs: "));
    count->setVisible(sequence);
    layout->addWidget(count);
    auto* box = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* ok = box->addButton(QCoreApplication::translate("Pairing", "Add to preview"), QDialogButtonBox::AcceptRole);
    layout->addWidget(box);
    const auto selected = [&] { return model->sourceRow(grid->currentIndex().row()); };
    const auto a = [&] { return original ? selected() : row.a; };
    const auto b = [&] { return original ? row.b : selected(); };
    const auto update = [&](bool reset) {
        const auto range = draft.range(a(), b());
        const int n = range["count"].toInt(), stop = range["blockedBy"].toInt();
        QSignalBlocker block(count);
        count->setMaximum(std::max(1, n));
        if (reset)
            count->setValue(count->maximum());
        count->setEnabled(n > 1);
        ok->setEnabled(n > 0 && (sequence || draft.owner(b()) != a()));
        QStringList lines;
        if (selected() < 0)
            lines << QCoreApplication::translate("Pairing", "Select a page");
        else {
            const auto pair = [&](int offset) {
                return draft.name(true, a() + offset) + QStringLiteral("  →  ") + draft.name(false, b() + offset);
            };
            lines << pair(0);
            if (sequence && count->value() > 1)
                lines << pair(count->value() - 1);
            if (stop >= 0 && (!n || (sequence && count->value() == n)))
                lines << QCoreApplication::translate("Pairing", "Stopped at pinned page %1.").arg(stop + 1);
            else if (!sequence && draft.owner(b()) >= 0 && draft.owner(b()) != a())
                lines << conflict(draft.owner(b()));
        }
        caption->setText(lines.join('\n'));
    };
    const auto filter = [&] {
        model->showRows(draft.candidates(original, around, tabs->currentIndex(), lookup->text()));
        const int pos = model->position(around);
        grid->setCurrentIndex(model->index(std::max(0, pos), 0));
        update(true);
    };
    QObject::connect(tabs, &QTabBar::currentChanged, &picker, filter);
    QObject::connect(lookup, &QLineEdit::textChanged, &picker, filter);
    QObject::connect(grid->selectionModel(), &QItemSelectionModel::currentChanged, &picker, [&] { update(true); });
    QObject::connect(count, &QSpinBox::valueChanged, &picker, [&] { update(false); });
    QObject::connect(grid, &QListView::doubleClicked, ok, &QPushButton::click);
    int target = -1;
    QObject::connect(box, &QDialogButtonBox::accepted, &picker, [&] {
        const int focus = a();
        if (sequence ? draft.pair(focus, b(), count->value(), false) : replacePage(&picker, draft, focus, b())) {
            target = focus;
            picker.accept();
        }
    });
    QObject::connect(box, &QDialogButtonBox::rejected, &picker, &QDialog::reject);
    QObject::connect(&draft, &Draft::invalidated, &picker, &QDialog::reject);
    filter();
    picker.resize(810, 640);
    picker.exec();
    return target;
}
} // namespace pairingui
