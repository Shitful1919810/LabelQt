#include "ReviewReportDialog.h"
#include "services/imagereview/ImageReviewSession.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QGridLayout>
#include <QLineEdit>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSignalBlocker>

using namespace labelqt::services;

void ReviewReportDialog::open(QWidget* parent, ImageReviewSession& session)
{
    auto* report = session.report();
    report->reset();
    QDialog dialog(parent);
    dialog.setObjectName("reviewReportDialog");
    dialog.setWindowTitle(tr("Export image review report"));
    auto* body = new QVBoxLayout(&dialog);
    body->setContentsMargins(20, 18, 20, 16);
    body->setSpacing(14);
    auto* controls = new QWidget;
    auto* columns = new QHBoxLayout(controls);
    columns->setContentsMargins(0, 0, 0, 0);
    columns->setSpacing(20);
    body->addWidget(controls, 1);
    auto* left = new QVBoxLayout;
    auto* right = new QVBoxLayout;
    columns->addLayout(left, 1);
    columns->addWidget(workspaceui::divider(&dialog, Qt::Vertical));
    columns->addLayout(right, 1);
    const auto heading = [](const QString& text) {
        auto* label = new QLabel(text);
        auto font = label->font();
        font.setBold(true);
        label->setFont(font);
        return label;
    };
    left->addWidget(heading(tr("Pages")));
    auto* scope = new QComboBox;
    scope->setObjectName("reportScope");
    scope->addItems({QCoreApplication::translate("labelqt::services::ReviewReport", "All pages"), tr("Current page"),
                     tr("Page range")});
    auto* range = new QLineEdit;
    range->setPlaceholderText("1, 3-5, 8");
    range->setMaxLength(256);
    left->addWidget(scope);
    left->addWidget(range);
    left->addSpacing(8);
    left->addWidget(heading(tr("Status")));
    auto* states = new QHBoxLayout;
    auto* unresolved = new QCheckBox(QCoreApplication::translate("labelqt::services::ReviewFeedback", "Open"));
    auto* resolved = new QCheckBox(QCoreApplication::translate("labelqt::services::ReviewFeedback", "Resolved"));
    unresolved->setChecked(true);
    resolved->setChecked(true);
    resolved->setObjectName("includeResolved");
    states->addWidget(unresolved);
    states->addWidget(resolved);
    left->addLayout(states);
    left->addSpacing(8);
    left->addWidget(heading(tr("Categories")));
    auto* grid = new QGridLayout;
    QList<QCheckBox*> categories;
    for (const auto& name : session.feedback()->categories()) {
        auto* box = new QCheckBox(name);
        box->setChecked(true);
        const int i = int(categories.size());
        grid->addWidget(box, i / 2, i % 2);
        categories.append(box);
    }
    left->addLayout(grid);
    left->addStretch();
    right->addWidget(heading(tr("Format")));
    auto* format = new QComboBox;
    format->addItems({"PDF   /   A4", "HTML"});
    right->addWidget(format);
    right->addSpacing(8);
    right->addWidget(heading(tr("Report layout")));
    auto* layout = new QComboBox;
    layout->setObjectName("reviewReportLayout");
    layout->addItems({tr("Annotated pages"), tr("Issue details")});
    layout->setCurrentIndex(report->preferAnnotated() ? 0 : 1);
    right->addWidget(layout);
    right->addSpacing(8);
    right->addWidget(heading(tr("Attachments")));
    auto* overview = new QCheckBox(tr("Page overview"));
    overview->setObjectName("reportOverview");
    auto* original = new QCheckBox(tr("Original images (A)"));
    right->addWidget(overview);
    right->addWidget(original);
    right->addSpacing(8);
    auto* title = heading({});
    auto* issue = new QComboBox;
    auto* translation = new QComboBox;
    for (auto* box : {issue, translation}) {
        box->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        box->setMinimumContentsLength(12);
        box->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    }
    auto* preview = new QPlainTextEdit;
    preview->setReadOnly(true);
    preview->setMinimumHeight(66);
    preview->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    right->addWidget(title);
    right->addWidget(issue);
    right->addWidget(translation);
    right->addWidget(preview, 1);
    right->addStretch();
    body->addWidget(workspaceui::divider(&dialog, Qt::Horizontal));
    auto* actions = new QHBoxLayout;
    auto* summary = heading({});
    summary->setWordWrap(true);
    summary->setTextFormat(Qt::PlainText);
    actions->addWidget(summary, 1);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Cancel);
    auto* submit = buttons->addButton(tr("Export..."), QDialogButtonBox::ActionRole);
    submit->setObjectName("exportReviewReport");
    submit->setIcon(workspaceui::icon("download", dialog.palette()));
    actions->addWidget(buttons);
    body->addLayout(actions);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    QObject::connect(report, &ReviewReport::invalidated, &dialog, &QDialog::reject);
    QObject::connect(report, &ReviewReport::saved, &dialog, &QDialog::accept);
    const auto update = [=] {
        controls->setEnabled(!report->busy());
        submit->setEnabled(report->count() > 0 && !report->busy());
        summary->setText(report->busy()               ? tr("Preparing report...")
                         : !report->error().isEmpty() ? report->error()
                                                      : report->summary());
        title->setText(tr("Translations (%1)").arg(report->attached()));
    };
    const auto showTranslation = [=](int index) {
        preview->setVisible(index > 0);
        preview->setPlainText(report->preview(issue->currentIndex()));
        right->setStretch(right->count() - 1, index > 0 ? 0 : 1);
    };
    const auto loadLabels = [=] {
        QSignalBlocker block(translation);
        translation->clear();
        translation->addItems(report->translations(issue->currentIndex()));
        translation->setCurrentIndex(report->selection(issue->currentIndex()));
        translation->setEnabled(translation->count() > 1);
        showTranslation(translation->currentIndex());
    };
    const auto filter = [=] {
        const bool annotated = layout->currentIndex() == 0;
        overview->setVisible(!annotated);
        range->setVisible(scope->currentIndex() == 2);
        int mask = 0;
        for (int i = 0; i < categories.size(); ++i)
            if (categories.at(i)->isChecked())
                mask |= 1 << i;
        report->filter(scope->currentIndex(), range->text(), mask,
                       int(unresolved->isChecked()) + 2 * int(resolved->isChecked()), overview->isChecked(),
                       original->isChecked(), annotated);
        QSignalBlocker block(issue);
        const auto previous = issue->currentText();
        issue->clear();
        issue->addItems(report->subjects());
        issue->setCurrentIndex(qMax(0, issue->findText(previous)));
        for (QWidget* control : QList<QWidget*>{title, issue, translation})
            control->setVisible(issue->count() > 0);
        loadLabels();
    };
    QObject::connect(report, &ReviewReport::changed, &dialog, update);
    QObject::connect(layout, &QComboBox::currentIndexChanged, &dialog, filter);
    QObject::connect(scope, &QComboBox::currentIndexChanged, &dialog, filter);
    QObject::connect(range, &QLineEdit::textChanged, &dialog, filter);
    for (auto* box : controls->findChildren<QCheckBox*>())
        QObject::connect(box, &QCheckBox::toggled, &dialog, filter);
    QObject::connect(issue, &QComboBox::currentIndexChanged, &dialog, loadLabels);
    QObject::connect(translation, &QComboBox::activated, &dialog, [=](int index) {
        report->select(issue->currentIndex(), index);
        showTranslation(index);
    });
    QObject::connect(submit, &QPushButton::clicked, report, &ReviewReport::prepare);
    QObject::connect(report, &ReviewReport::ready, &dialog, [&] {
        const bool gaps = !report->warnings().isEmpty();
        if (gaps) {
            QMessageBox ask(QMessageBox::Warning, dialog.windowTitle(),
                            tr("Some evidence is unavailable. Use placeholders?"),
                            QMessageBox::Yes | QMessageBox::Cancel, &dialog);
            ask.setDefaultButton(QMessageBox::Cancel);
            ask.setDetailedText(report->warnings().join('\n'));
            ask.setInformativeText(report->warnings().mid(0, 4).join('\n'));
            if (ask.exec() != QMessageBox::Yes)
                return;
        }
        const bool pdf = format->currentIndex() == 0;
        const QString suffix = pdf ? ".pdf" : ".html";
        auto path = QFileDialog::getSaveFileName(&dialog, dialog.windowTitle(), "image-review" + suffix,
                                                 pdf ? "PDF (*.pdf)" : "HTML (*.html)", nullptr,
                                                 QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty())
            return;
        if (!path.endsWith(suffix, Qt::CaseInsensitive))
            path += suffix;
        // Confirm the final filename, including a suffix we may have added ourselves.
        std::optional<QFileInfo> replacement;
        QFileInfo destination(path);
        destination.stat();
        if (destination.exists() || destination.isSymLink()) {
            if (!destination.isFile() || destination.isSymLink()) {
                QMessageBox::warning(
                    &dialog, dialog.windowTitle(),
                    QCoreApplication::translate("AtomicFileWriter", "Not a regular file: %1").arg(path));
                return;
            }
            QMessageBox ask(QMessageBox::Question, dialog.windowTitle(), tr("Replace the existing file?"),
                            QMessageBox::Yes | QMessageBox::Cancel, &dialog);
            ask.setTextFormat(Qt::PlainText);
            ask.setInformativeText(QDir::toNativeSeparators(path));
            ask.setDefaultButton(QMessageBox::Cancel);
            if (ask.exec() != QMessageBox::Yes)
                return;
            replacement = destination;
        }
        report->save(path, pdf ? ImageReviewReportService::Format::Pdf : ImageReviewReportService::Format::Html, gaps,
                     replacement);
    });
    filter();
    dialog.resize(720, 494);
    dialog.exec();
    QObject::disconnect(report, nullptr, &dialog, nullptr);
    report->discard();
}
