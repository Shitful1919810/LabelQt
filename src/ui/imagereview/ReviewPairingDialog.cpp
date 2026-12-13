#include "ReviewPairingDialog.h"
#include "ImageReviewWindow.h"
#include "ReviewPreviewLoader.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

void showReviewPairing(QWidget* parent, labelqt::services::ImageReviewSession& session)
{
    QDialog dialog(parent);
    dialog.setWindowTitle(ImageReviewWindow::tr("Pair pages..."));
    auto* layout = new QVBoxLayout(&dialog);
    auto* prompt = new QLabel(session.choosingOriginal() ? ImageReviewWindow::tr("Choose original")
                                                         : ImageReviewWindow::tr("Choose result"),
                              &dialog);
    layout->addWidget(prompt);
    auto* choices = new QComboBox(&dialog);
    choices->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choices->addItem(ImageReviewWindow::tr("Unpair"));
    choices->addItems(session.candidates());
    choices->setCurrentIndex(session.candidate() + 1);
    layout->addWidget(choices);
    auto* thumbs = new QHBoxLayout;
    layout->addLayout(thumbs);
    ReviewPreviewLoader loaders[2];
    for (int i = 0; i < 2; ++i) {
        auto* label = new QLabel(&dialog);
        label->setFixedHeight(144);
        label->setAlignment(Qt::AlignCenter);
        thumbs->addWidget(label, 1);
        auto select = [&session, label, i, choices, &loaders] {
            label->clear();
            loaders[i].request(
                session.previewPage(i == 0, choices->currentIndex() - 1), {220, 144},
                [label](const QString&, const QImage& image) { label->setPixmap(QPixmap::fromImage(image)); });
        };
        select();
        if ((i == 0) == session.choosingOriginal())
            QObject::connect(choices, &QComboBox::currentIndexChanged, &dialog, select);
    }
    auto* sequence = new QCheckBox(ImageReviewWindow::tr("Continue in order until the next manual pair"), &dialog);
    auto* controls = new QHBoxLayout;
    layout->addLayout(controls);
    controls->addWidget(sequence);
    auto* quantity = new QSpinBox(&dialog);
    quantity->setMinimum(1);
    controls->addWidget(quantity);
    auto* preview = new QPlainTextEdit(&dialog);
    preview->setReadOnly(true);
    layout->addWidget(preview);
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
    layout->addWidget(buttons);
    const auto count = [&] { return sequence->isEnabled() && sequence->isChecked() ? quantity->value() : 1; };
    const auto range = [&] {
        quantity->setMaximum(session.maximumCount(choices->currentIndex() - 1));
        quantity->setValue(quantity->maximum());
        sequence->setEnabled(quantity->maximum() > 1);
    };
    range();
    const auto refresh = [&] {
        quantity->setVisible(sequence->isEnabled() && sequence->isChecked());
        const auto text = session.preview(choices->currentIndex() - 1, count());
        preview->setPlainText(text);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!text.isEmpty());
    };
    QObject::connect(choices, &QComboBox::currentIndexChanged, &dialog, range);
    QObject::connect(quantity, &QSpinBox::valueChanged, &dialog, refresh);
    QObject::connect(sequence, &QCheckBox::toggled, &dialog, refresh);
    QObject::connect(choices, &QComboBox::currentIndexChanged, &dialog, refresh);
    QObject::connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    QObject::connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refresh();
    dialog.resize(540, 490);
    if (dialog.exec() == QDialog::Accepted)
        session.assign(choices->currentIndex() - 1, count());
}
