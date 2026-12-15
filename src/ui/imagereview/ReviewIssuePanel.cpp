#include "ReviewIssuePanel.h"
#include "ReviewReportDialog.h"
#include "core/AppPreferences.h"
#include "core/AtomicFileWriter.h"
#include "services/imagereview/ImageReviewSession.h"
#include "ui/ShortcutUtils.h"
#include "ui/widgets/SpecialSymbolController.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QInputMethod>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

using namespace labelqt::services;
ReviewIssuePanel::ReviewIssuePanel(ImageReviewSession& session, QWidget* parent) : QWidget(parent)
{
    auto* feedback = session.feedback();
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(12, 8, 12, 10);
    setFixedWidth(std::clamp(fontMetrics().horizontalAdvance("000000000000000000000000000000"), 270, 340));
    auto* header = new QHBoxLayout;
    auto* title = new QLabel(this);
    auto font = title->font();
    font.setBold(true);
    title->setFont(font);
    header->addWidget(title, 1);
    auto* close = workspaceui::tool(this, "x", tr("Close"));
    header->addWidget(close);
    outer->addLayout(header);
    connect(close, &QToolButton::clicked, this, [this, feedback] {
        feedback->cancel();
        hide();
    });
    outer->addWidget(workspaceui::divider(this, Qt::Horizontal));
    m_editor = new QWidget(this);
    m_editor->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
    auto* form = new QVBoxLayout(m_editor);
    form->setContentsMargins(0, 0, 0, 0);
    auto* subject = new QLabel;
    subject->setFont(font);
    auto* labelRow = new QHBoxLayout;
    labelRow->addWidget(subject, 1);
    m_symbols = new SpecialSymbolController(m_editor);
    labelRow->addWidget(m_symbols->button());
    auto* redraw = workspaceui::tool(this, "square-dashed-mouse-pointer", tr("Redraw"), true);
    labelRow->addWidget(redraw);
    form->addLayout(labelRow);
    auto* category = new QComboBox;
    m_category = category;
    category->setObjectName("reviewCategory");
    form->addWidget(category);
    auto* note = new QPlainTextEdit;
    m_symbols->attach(note);
    note->setObjectName("reviewNote");
    note->setPlaceholderText(tr("Note (optional, 240 characters)"));
    note->setFixedHeight(fontMetrics().height() * 4 + 12);
    form->addWidget(note);
    auto* resolved = new QCheckBox(QCoreApplication::translate("labelqt::services::ReviewFeedback", "Resolved"));
    auto* reference = new QCheckBox(tr("Include original crop"));
    form->addWidget(resolved);
    form->addWidget(reference);
    auto* commands = new QHBoxLayout;
    const auto button = [this](QString text) {
        auto* b = new QPushButton(text, this);
        b->setAutoDefault(false);
        b->setMinimumHeight(32);
        return b;
    };
    auto* save = button(tr("Save issue"));
    m_save = save;
    save->setObjectName("reviewSaveIssue");
    auto* cancel = button(tr("Cancel"));
    auto* remove = workspaceui::tool(this, "trash-2", tr("Delete issue"));
    commands->addWidget(save, 1);
    commands->addWidget(cancel);
    commands->addWidget(remove);
    form->addLayout(commands);
    auto* preview = button(tr("Preview feedback"));
    preview->setObjectName("reviewRender");
    form->addWidget(preview);
    auto* image = new QLabel;
    image->setAlignment(Qt::AlignCenter);
    image->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    image->setMinimumHeight(96);
    auto* output = new QWidget(this);
    auto* result = new QVBoxLayout(output);
    result->setContentsMargins(0, 0, 0, 0);
    result->addWidget(image, 1);
    auto* copy = button(tr("Copy image"));
    copy->setObjectName("reviewCopy");
    auto* download = button(tr("Save PNG..."));
    auto* back = button(tr("Back"));
    auto* both = button(tr("Save issue and copy"));
    result->addWidget(copy);
    result->addWidget(both);
    result->addWidget(download);
    result->addWidget(back);
    outer->addWidget(m_editor);
    outer->addWidget(output, 3);
    output->hide();
    m_editor->hide();
    auto* list = new QListWidget;
    list->setObjectName("reviewIssueList");
    list->setFrameShape(QFrame::NoFrame);
    list->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    list->setTextElideMode(Qt::ElideMiddle);
    list->setMinimumHeight(48);
    auto* empty = new QLabel(tr("No issues yet"));
    empty->setAlignment(Qt::AlignCenter);
    outer->addWidget(empty, 1);
    outer->addWidget(list, 1);
    auto* space = new QWidget;
    outer->addWidget(space, 1);
    space->hide();
    auto* report = button(ReviewReportDialog::tr("Export image review report"));
    report->setIcon(workspaceui::icon("file-text", palette()));
    report->setObjectName("openReviewReport");
    outer->addWidget(report);
    connect(report, &QPushButton::clicked, this, [this, &session] { ReviewReportDialog::open(this, session); });
    const auto reportState = [=, &session] {
        report->setVisible(!feedback->editing() && !feedback->issues().isEmpty());
        report->setEnabled(!session.loading());
    };
    connect(feedback, &ReviewFeedback::changed, this, reportState);
    connect(&session, &ImageReviewSession::stateChanged, this, reportState);
    reportState();
    const auto refresh = [=, this] {
        list->clear();
        const auto issues = feedback->issues();
        title->setText(tr("Issues (%1)").arg(issues.size()));
        empty->setVisible(issues.isEmpty() && m_editor->isHidden() && output->isHidden());
        list->setVisible(!issues.isEmpty());
        space->setVisible(issues.isEmpty() && !m_editor->isHidden());
        for (const auto& item : issues) {
            const auto o = item.toMap();
            auto* entry = new QListWidgetItem(o["caption"].toString() + "\n" + o["name"].toString(), list);
            entry->setData(Qt::UserRole, o["number"]);
            entry->setSizeHint({0, fontMetrics().height() * 2 + 14});
            entry->setForeground(o["resolved"].toBool() ? palette().placeholderText() : palette().text());
        }
    };
    connect(&session, &ImageReviewSession::mappingChanged, this, refresh);
    connect(list, &QListWidget::itemClicked, this,
            [feedback](QListWidgetItem* entry) { feedback->open(entry->data(Qt::UserRole).toInt()); });
    connect(feedback, &ReviewFeedback::editRequested, this,
            [=, this, &session](int number, int type, QString text, bool done) {
                const bool missing = type == labelqt::core::ReviewIssue::Missing;
                subject->setText(number ? QStringLiteral("#%1").arg(number) : tr("New issue"));
                redraw->setVisible(!missing);
                category->clear();
                category->addItems(feedback->categories().mid(0, feedback->missingCategory() + int(missing)));
                category->setEnabled(!missing);
                category->setCurrentIndex(type);
                note->setPlainText(text);
                resolved->setChecked(done);
                resolved->setVisible(number != 0);
                remove->setVisible(number != 0);
                reference->setVisible(!missing && session.pair()->ready() && session.pair()->similarAspect());
                reference->setChecked(false);
                output->hide();
                empty->hide();
                space->setVisible(list->count() == 0);
                m_editor->show();
                show();
                note->setFocus();
            });
    connect(session.pair(), &ImageReviewPair::linkChanged, this, [&session, reference, category] {
        reference->setVisible(category->isEnabled() && session.pair()->similarAspect());
    });
    connect(feedback, &ReviewFeedback::dismissed, this, [=, this] {
        space->hide();
        output->hide();
        m_editor->hide();
        empty->setVisible(list->count() == 0);
    });
    connect(feedback, &ReviewFeedback::changed, this, [=, this] { m_editor->setEnabled(!feedback->busy()); });
    connect(redraw, &QToolButton::clicked, this,
            [=] { feedback->redraw(category->currentIndex(), note->toPlainText(), resolved->isChecked()); });
    connect(feedback, &ReviewFeedback::redrawing, m_editor, &QWidget::hide);
    connect(cancel, &QPushButton::clicked, feedback, &ReviewFeedback::cancel);
    connect(remove, &QToolButton::clicked, feedback, &ReviewFeedback::remove);
    connect(save, &QPushButton::clicked, this,
            [=] { feedback->save(category->currentIndex(), note->toPlainText(), resolved->isChecked()); });
    connect(preview, &QPushButton::clicked, this, [=] {
        feedback->render(category->currentIndex(), note->toPlainText(), resolved->isChecked(),
                         reference->isVisible() && reference->isChecked());
    });
    connect(feedback, &ReviewFeedback::previewChanged, this, [=, this] {
        if (feedback->png().isEmpty())
            return;
        space->hide();
        m_editor->hide();
        output->show();
        image->setPixmap(QPixmap::fromImage(QImage::fromData(feedback->png()))
                             .scaled(width() - 24, 320, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    });
    connect(back, &QPushButton::clicked, this, [=, this] {
        feedback->discardPreview();
        output->hide();
        m_editor->show();
        note->setFocus();
        space->setVisible(list->count() == 0);
    });
    const auto copyImage = [=](bool record) {
        const auto data = feedback->png();
        if (!data.isEmpty() && (!record || feedback->recordPreview())) {
            QApplication::clipboard()->setImage(QImage::fromData(data));
            feedback->cancel();
        }
    };
    connect(copy, &QPushButton::clicked, this, [copyImage] { copyImage(false); });
    connect(both, &QPushButton::clicked, this, [copyImage] { copyImage(true); });
    connect(download, &QPushButton::clicked, this, [this, feedback, &session] {
        const auto bytes = feedback->png();
        auto path = QFileDialog::getSaveFileName(this, tr("Save PNG..."), "feedback.png", "PNG (*.png)", nullptr,
                                                 QFileDialog::DontConfirmOverwrite);
        if (path.isEmpty())
            return;
        if (!path.endsWith(".png", Qt::CaseInsensitive))
            path += ".png";
        if (auto ok = labelqt::core::AtomicFileWriter::writeNew(path, bytes); !ok)
            session.showError(ok.error());
    });
    refresh();
}
void ReviewIssuePanel::setShortcuts(const labelqt::core::AppPreferences& preferences)
{
    m_symbols->setPreferences(preferences);
    m_saveKey = preferences.imageReviewSaveIssueShortcut();
    m_nextCategoryKey = preferences.imageReviewNextCategoryShortcut();
    m_save->setToolTip(m_saveKey.toString(QKeySequence::NativeText));
    m_category->setToolTip(m_nextCategoryKey.toString(QKeySequence::NativeText));
}

bool ReviewIssuePanel::handleEditorKey(const QKeyEvent& event)
{
    if (!m_editor->isVisible() || !m_editor->isEnabled() || !m_editor->isAncestorOf(QApplication::focusWidget()))
        return false;
    using labelqt::core::AppPreferences;
    const auto key = AppPreferences::normalizedShortcutKey(labelqt::ui::normalizedShortcutKeyCombination(event));
    const auto matches = [key](const QKeySequence& sequence) {
        return !sequence.isEmpty() && key == AppPreferences::normalizedShortcutKey(sequence[0]);
    };
    const bool save = matches(m_saveKey);
    if (!save && (!matches(m_nextCategoryKey) || !m_category->isEnabled() || !m_category->count()))
        return false;
    if (event.type() == QEvent::KeyPress && !event.isAutoRepeat()) {
        if (save) {
            QGuiApplication::inputMethod()->commit();
            m_save->click();
        }
        else {
            m_category->setCurrentIndex((m_category->currentIndex() + 1) % m_category->count());
        }
    }
    return true;
}

ReviewIssuePanel::~ReviewIssuePanel()
{
    for (auto* child : findChildren<QObject*>())
        disconnect(child, nullptr, this, nullptr);
}
