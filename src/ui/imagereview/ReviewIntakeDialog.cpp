#include "ReviewIntakeDialog.h"
#include "services/imagereview/ReviewIntake.h"
#include <QDialog>
#include <QDialogButtonBox>
#include <QHeaderView>
#include <QLabel>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QTabBar>
#include <QTreeWidget>
#include <QVBoxLayout>

using labelqt::services::ReviewIntake;
void ReviewIntakeDialog::preview(QWidget* parent, ReviewIntake& intake)
{
    if (!intake.pending())
        return;
    QDialog dialog(parent);
    dialog.setObjectName("reviewRevision");
    dialog.setWindowTitle(intake.importing() ? tr("Continue review") : tr("Load revisions"));
    auto* layout = new QVBoxLayout(&dialog);
    layout->setContentsMargins(18, 16, 18, 14);
    layout->setSpacing(10);
    auto* heading = new QLabel;
    heading->setTextFormat(Qt::PlainText);
    heading->setText(heading->fontMetrics().elidedText(intake.title(), Qt::ElideMiddle, 500));
    heading->setToolTip(intake.title().toHtmlEscaped());
    auto bold = heading->font();
    bold.setBold(true);
    heading->setFont(bold);
    layout->addWidget(heading);
    auto* mode = new QTabBar;
    mode->setObjectName("revisionMode");
    mode->addTab(tr("Full set"));
    mode->addTab(tr("Patch"));
    mode->setVisible(!intake.importing());
    layout->addWidget(mode);
    auto* hint = new QLabel;
    hint->setWordWrap(true);
    layout->addWidget(hint);
    auto* summary = new QLabel;
    summary->setFont(bold);
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* list = new QTreeWidget;
    list->setRootIsDecorated(false);
    list->setUniformRowHeights(true);
    list->setColumnCount(3);
    list->setHeaderHidden(true);
    list->header()->setStretchLastSection(false);
    list->header()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    list->header()->setSectionResizeMode(1, QHeaderView::Stretch);
    list->header()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    list->setTextElideMode(Qt::ElideMiddle);
    layout->addWidget(list, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* apply = buttons->addButton(intake.importing() ? tr("Continue review") : tr("Load and recheck"),
                                     QDialogButtonBox::AcceptRole);
    layout->addWidget(buttons);
    const auto refresh = [&] {
        hint->setText(intake.importing() ? tr("Replace local checks and issues. A recovery copy will be kept.")
                      : intake.patch()   ? tr("Only matching pages will be replaced.")
                                         : tr("Omitted images will be marked missing. The old record is kept."));
        summary->setText(intake.error().isEmpty() ? intake.summary() : intake.error());
        apply->setEnabled(intake.error().isEmpty());
        list->clear();
        const auto changes = intake.changes();
        const bool dark = dialog.palette().color(QPalette::Base).lightness() < 128;
        for (const auto& item : changes) {
            const auto o = item.toMap();
            auto* entry =
                new QTreeWidgetItem(list, {o["kind"].toString(), o["name"].toString(), o["detail"].toString()});
            entry->setSizeHint(
                0, {dialog.fontMetrics().horizontalAdvance(entry->text(0)) + 18, dialog.fontMetrics().height() + 16});
            entry->setToolTip(1, entry->text(1).toHtmlEscaped());
            entry->setForeground(0, o["missing"].toBool() ? QColor(dark ? "#ff9999" : "#ad2929")
                                                          : dialog.palette().color(QPalette::Link));
        }
        list->setVisible(!changes.isEmpty());
        if (dialog.isVisible())
            dialog.resize(dialog.width(),
                          changes.isEmpty() ? 200 : std::clamp(240 + int(changes.size()) * 36, 300, 480));
    };
    QObject::connect(mode, &QTabBar::currentChanged, &dialog, [&](int index) { intake.setPatch(index == 1); });
    QObject::connect(&intake, &ReviewIntake::changed, &dialog, [&] {
        if (intake.pending())
            refresh();
        else
            dialog.close();
    });
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(apply, &QPushButton::clicked, &intake, &ReviewIntake::apply);
    refresh();
    dialog.resize(600, list->isHidden() ? 200 : std::clamp(240 + int(intake.changes().size()) * 36, 300, 480));
    dialog.exec();
    intake.discard();
}
void ReviewIntakeDialog::history(QWidget* parent, ReviewIntake& intake)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(tr("Recovery copies"));
    auto* layout = new QVBoxLayout(&dialog);
    auto* list = new QListWidget;
    list->addItems(intake.copies());
    list->setCurrentRow(0);
    layout->addWidget(list);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Open | QDialogButtonBox::Cancel);
    auto* remove = buttons->addButton(tr("Delete copy"), QDialogButtonBox::DestructiveRole);
    layout->addWidget(buttons);
    QObject::connect(remove, &QPushButton::clicked, &dialog, [&] {
        if (list->currentItem() &&
            QMessageBox::question(&dialog, dialog.windowTitle(), tr("Delete this recovery copy?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes &&
            intake.removeCopy(list->currentItem()->text()))
            delete list->takeItem(list->currentRow());
        if (!list->count())
            dialog.reject();
    });
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    dialog.resize(500, 340);
    if (dialog.exec() && list->currentItem())
        intake.restore(list->currentItem()->text());
}
