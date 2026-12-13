#include "ImageReviewWindow.h"
#include "ReviewCanvas.h"
#include "services/project/ProjectCreationService.h"
#include "services/project/SessionStateStore.h"
#ifdef LABELQT_DESKTOP_ARCHIVES
#include "services/transfer/ReviewArchive.h"
#endif
#include "ui/widgets/DialogWindowUtils.h"
#include "ui/widgets/GroupFilterComboBox.h"

#include "core/RuntimePaths.h"
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QLabel>
#include <QMenu>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QToolButton>
#include <QVBoxLayout>
#include <utility>

using labelqt::services::ImageReviewPair;
using labelqt::services::ImageReviewSession;
using labelqt::services::ReviewSource;

namespace {
QString draftFolder()
{
    const auto root = labelqt::core::userDataDirectory();
    return root.isEmpty() ? QString{} : QDir(root).filePath("image-review");
}
} // namespace

ImageReviewWindow::ImageReviewWindow(const labelqt::core::AppPreferences& preferences, QWidget* parent)
    : QDialog(parent), m_session(draftFolder()), m_pair(*m_session.pair()), m_styles(preferences.groupStyles())
{
    setWindowTitle(tr("Image review"));
    labelqt::ui::configureLargeDialogWindow(*this, {1140, 780}, false);
    auto* layout = new QVBoxLayout(this);
    auto* tools = new QHBoxLayout;
    layout->addLayout(tools);
    const auto button = [this](QHBoxLayout* row, const QString& text) {
        auto* b = new QPushButton(text, this);
        b->setAutoDefault(false);
        row->addWidget(b);
        return b;
    };
    m_linked = new QCheckBox(tr("Link views"), this);
    tools->addWidget(m_linked);
    connect(m_linked, &QCheckBox::clicked, &m_pair, &ImageReviewPair::setLinked);
    connect(button(tools, tr("Fit width")), &QPushButton::clicked, this,
            [this] { m_pair.fitWidth(m_a.canvas->viewport()->size()); });
    m_warning = new QLabel(tr("Different aspect ratios"), this);
    tools->addWidget(m_warning);
    tools->addStretch();
    m_showLabels = new QCheckBox(tr("Show labels"), this);
    m_showLabels->setObjectName("reviewShowLabels");
    tools->addWidget(m_showLabels);
    auto* labelSource = new QComboBox(this);
    labelSource->setObjectName("reviewLabelSource");
    labelSource->setPlaceholderText(tr("Choose label TXT"));
    labelSource->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    labelSource->setMinimumContentsLength(14);
    labelSource->hide();
    tools->addWidget(labelSource);
    connect(labelSource, &QComboBox::activated, &m_session, &ImageReviewSession::selectLabelSource);
    connect(&m_session, &ImageReviewSession::labelSourceChanged, this, [this, labelSource] {
        labelSource->clear();
        labelSource->addItems(m_session.labelSources());
        labelSource->setCurrentIndex(m_session.labelSource());
        labelSource->setVisible(labelSource->count() > 1);
        m_a.canvas->setLabels(m_pair.labels());
    });
    m_filter = new GroupFilterComboBox(this);
    m_filter->setMaximumWidth(180);
    tools->addWidget(m_filter);
    m_previous = button(tools, tr("Previous label"));
    m_counter = new QLabel(this);
    tools->addWidget(m_counter);
    m_next = button(tools, tr("Next label"));
    m_next->setObjectName("reviewNextLabel");
    connect(m_showLabels, &QCheckBox::clicked, &m_pair, &ImageReviewPair::setShowLabels);
    connect(m_filter, &GroupFilterComboBox::selectedGroupsChanged, &m_pair, &ImageReviewPair::setFilter);
    connect(m_previous, &QPushButton::clicked, this, [this] { m_pair.locate(m_pair.row() - 1); });
    connect(m_next, &QPushButton::clicked, this, [this] { m_pair.locate(m_pair.row() + 1); });

    setupNavigation(layout);
    auto* panes = new QHBoxLayout;
    layout->addLayout(panes, 1);
    for (auto* pane : {&m_a, &m_b}) {
        const bool original = pane == &m_a;
        auto* column = new QVBoxLayout;
        panes->addLayout(column, 1);
        auto* header = new QHBoxLayout;
        column->addLayout(header);
        auto* choose = button(header, original ? tr("A: Original...") : tr("B: Result..."));
        connect(choose, &QPushButton::clicked, this, [this, original] { chooseImage(original, Input::Files); });
        connect(button(header, tr("Folder...")), &QPushButton::clicked, this,
                [this, original] { chooseImage(original, Input::Directory); });
#ifdef LABELQT_DESKTOP_ARCHIVES
        connect(button(header, tr("Archive...")), &QPushButton::clicked, this,
                [this, original] { chooseImage(original, Input::Archive); });
#endif
        if (original) {
            m_projectPage = button(header, tr("Current project page"));
            m_projectPage->setObjectName("reviewProjectPage");
            connect(m_projectPage, &QPushButton::clicked, this, &ImageReviewWindow::projectPageRequested);
        }
        pane->title = new QLabel(this);
        pane->title->setTextFormat(Qt::PlainText);
        pane->title->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
        header->addWidget(pane->title, 1);
        pane->canvas = new ReviewCanvas(original ? *m_pair.original() : *m_pair.result(), this);
        pane->canvas->setObjectName(original ? "reviewOriginal" : "reviewResult");
        pane->canvas->setPreferences(preferences);
        column->addWidget(pane->canvas, 1);
    }
    connect(&m_pair, &ImageReviewPair::linkChanged, this, &ImageReviewWindow::refreshTools);
    connect(&m_pair, &ImageReviewPair::labelsChanged, this, &ImageReviewWindow::refreshLabels);
    connect(&m_pair, &ImageReviewPair::selectionChanged, this, [this] {
        m_a.canvas->setSelectedLabel(m_pair.sourceIndex());
        refreshTools();
    });
    connect(&m_pair, &ImageReviewPair::groupsChanged, this, [this] {
        m_filter->setGroups(m_pair.groups(), m_styles);
        m_a.canvas->setGroups(m_pair.groups());
    });
    connect(&m_session, &ImageReviewSession::currentChanged, this, [this] {
        load(m_a, m_session.page(true));
        load(m_b, m_session.page(false));
    });
    setProjectAvailable(false);
    refreshLabels();
}

ImageReviewWindow::~ImageReviewWindow()
{
    for (auto* child : findChildren<QObject*>())
        disconnect(child, nullptr, this, nullptr);
    // The canvases borrow the pair, which is destroyed before QDialog's children.
    delete m_a.canvas;
    delete m_b.canvas;
}

void ImageReviewWindow::setupNavigation(QVBoxLayout* layout)
{
    auto* row = new QHBoxLayout;
    layout->addLayout(row);
    auto* previous = new QToolButton(this);
    auto* next = new QToolButton(this);
    previous->setArrowType(Qt::LeftArrow);
    next->setArrowType(Qt::RightArrow);
    auto* pages = new QComboBox(this);
    pages->setObjectName("reviewPages");
    pages->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    auto* summary = new QLabel(this);
    auto* correct = new QPushButton(tr("Pair pages..."), this);
    correct->setObjectName("reviewCorrect");
    correct->setAutoDefault(false);
    auto* options = new QToolButton(this);
    options->setText(tr("Pairing"));
    options->setPopupMode(QToolButton::InstantPopup);
    auto* menu = new QMenu(options);
    options->setMenu(menu);
    auto* undo = menu->addAction(tr("Undo pairing"), &m_session, &ImageReviewSession::undo);
    auto* redo = menu->addAction(tr("Redo pairing"), &m_session, &ImageReviewSession::redo);
    menu->addSeparator();
    menu->addAction(tr("Open record..."), this, [this] { chooseRecord(false); });
    menu->addAction(tr("Save a copy..."), this, [this] { chooseRecord(true); });
    auto* cancel = new QPushButton(tr("Cancel scan"), this);
    cancel->setAutoDefault(false);
    row->addWidget(previous);
    row->addWidget(pages, 1);
    row->addWidget(next);
    row->addWidget(summary);
    row->addWidget(correct);
    row->addWidget(options);
    row->addWidget(cancel);
    auto* error = new QLabel(this);
    error->setWordWrap(true);
    error->setTextFormat(Qt::PlainText);
    layout->addWidget(error);
    connect(cancel, &QPushButton::clicked, &m_session, &ImageReviewSession::cancel);
    connect(correct, &QPushButton::clicked, this, &ImageReviewWindow::pairPages);
    connect(previous, &QToolButton::clicked, this, [this] { m_session.navigate(m_session.index() - 1); });
    connect(next, &QToolButton::clicked, this, [this] { m_session.navigate(m_session.index() + 1); });
    connect(pages, &QComboBox::activated, &m_session, &ImageReviewSession::navigate);
    connect(&m_session, &ImageReviewSession::mappingChanged, this, [this, pages, summary, undo, redo] {
        pages->clear();
        pages->addItems(m_session.rows());
        summary->setText(m_session.summary());
        undo->setEnabled(m_session.canUndo());
        redo->setEnabled(m_session.canRedo());
    });
    const auto refresh = [this, pages, previous, next, error, cancel, correct, options] {
        pages->setCurrentIndex(m_session.index());
        previous->setEnabled(m_session.index() > 0);
        next->setEnabled(m_session.index() + 1 < pages->count());
        error->setText(m_session.error());
        error->setVisible(!m_session.error().isEmpty());
        cancel->setVisible(m_session.loading());
        correct->setEnabled(m_session.hasBoth() && !m_session.loading());
        options->setEnabled(correct->isEnabled());
    };
    connect(&m_session, &ImageReviewSession::currentChanged, this, refresh);
    connect(&m_session, &ImageReviewSession::stateChanged, this, refresh);
    refresh();
}

void ImageReviewWindow::pairPages()
{
    QDialog dialog(this);
    dialog.setWindowTitle(tr("Pair pages..."));
    auto* layout = new QVBoxLayout(&dialog);
    auto* prompt = new QLabel(m_session.choosingOriginal() ? tr("Choose original") : tr("Choose result"), &dialog);
    layout->addWidget(prompt);
    auto* choices = new QComboBox(&dialog);
    choices->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    choices->addItem(tr("Unpair"));
    choices->addItems(m_session.candidates());
    choices->setCurrentIndex(m_session.candidate() + 1);
    layout->addWidget(choices);
    auto* thumbs = new QHBoxLayout;
    layout->addLayout(thumbs);
    ReviewPreviewLoader loaders[2];
    for (int i = 0; i < 2; ++i) {
        auto* label = new QLabel(&dialog);
        label->setFixedHeight(144);
        label->setAlignment(Qt::AlignCenter);
        thumbs->addWidget(label, 1);
        auto select = [this, label, i, choices, &loaders] {
            label->clear();
            loaders[i].request(
                m_session.previewPage(i == 0, choices->currentIndex() - 1), {220, 144},
                [label](const QString&, const QImage& image) { label->setPixmap(QPixmap::fromImage(image)); });
        };
        select();
        if ((i == 0) == m_session.choosingOriginal())
            connect(choices, &QComboBox::currentIndexChanged, &dialog, select);
    }
    auto* sequence = new QCheckBox(tr("Continue in order until the next manual pair"), &dialog);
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
        quantity->setMaximum(m_session.maximumCount(choices->currentIndex() - 1));
        quantity->setValue(quantity->maximum());
        sequence->setEnabled(quantity->maximum() > 1);
    };
    range();
    const auto refresh = [&] {
        quantity->setVisible(sequence->isEnabled() && sequence->isChecked());
        const auto text = m_session.preview(choices->currentIndex() - 1, count());
        preview->setPlainText(text);
        buttons->button(QDialogButtonBox::Ok)->setEnabled(!text.isEmpty());
    };
    connect(choices, &QComboBox::currentIndexChanged, &dialog, range);
    connect(quantity, &QSpinBox::valueChanged, &dialog, refresh);
    connect(sequence, &QCheckBox::toggled, &dialog, refresh);
    connect(choices, &QComboBox::currentIndexChanged, &dialog, refresh);
    connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);
    refresh();
    dialog.resize(540, 490);
    if (dialog.exec() == QDialog::Accepted)
        m_session.assign(choices->currentIndex() - 1, count());
}

void ImageReviewWindow::chooseRecord(bool save)
{
    const auto filter = tr("Review record (*.labelqt-qc.json)");
    auto path = save ? QFileDialog::getSaveFileName(this, tr("Save a copy..."), {}, filter)
                     : QFileDialog::getOpenFileName(this, tr("Open record..."), {}, filter);
    if (path.isEmpty())
        return;
    if (save) {
        if (!path.endsWith(".labelqt-qc.json", Qt::CaseInsensitive))
            path += ".labelqt-qc.json";
        m_session.exportRecord(path);
    }
    else
        m_session.importRecord(path);
}

void ImageReviewWindow::chooseImage(bool original, Input input)
{
    using namespace labelqt::services;
    const auto scope = original ? FileDialogScope::ReviewOriginal : FileDialogScope::ReviewResult;
    const SessionStateStore store;
    const auto title = original ? tr("A: Original...") : tr("B: Result...");
    const auto folder = store.lastFileDialogDirectory(scope);
    if (input == Input::Directory) {
        const auto dir = QFileDialog::getExistingDirectory(this, title, folder);
        if (!dir.isEmpty()) {
            store.saveLastFileDialogPath(scope, dir);
            m_session.load(original,
                           [dir, original](const auto& stop) { return ReviewSource::directory(dir, stop, original); });
        }
        return;
    }
#ifdef LABELQT_DESKTOP_ARCHIVES
    if (input == Input::Archive) {
        const auto path = QFileDialog::getOpenFileName(
            this, title, folder, tr("Archives (%1)").arg("*.zip *.7z *.rar *.tar *.tar.gz *.tgz *.cbz *.cbr *.cb7"));
        if (!path.isEmpty()) {
            store.saveLastFileDialogPath(scope, path);
            openArchive(original, path);
        }
        return;
    }
#endif
    const auto paths = QFileDialog::getOpenFileNames(
        this, title, folder, tr("Images (%1)").arg(ProjectCreationService::supportedImageNameFilters().join(' ')));
    if (!paths.isEmpty()) {
        store.saveLastFileDialogPath(scope, paths.first());
        openImages(original, paths);
    }
}

#ifdef LABELQT_DESKTOP_ARCHIVES
void ImageReviewWindow::openArchive(bool original, const QString& path)
{
    m_session.load(original, [path, original](const auto& stop) {
        return labelqt::services::ReviewArchive::open(path, stop, original);
    });
}
#endif

void ImageReviewWindow::openImages(bool original, const QStringList& paths)
{
    m_session.load(original, [paths](const auto& stop) { return ReviewSource::files(paths, stop); });
}

void ImageReviewWindow::setProjectAvailable(bool available)
{
    m_projectPage->setVisible(available);
}

void ImageReviewWindow::setProject(const labelqt::core::Project& project, int index)
{
    setProjectAvailable(true);
    m_session.load(true, [project, index](const auto& stop) { return ReviewSource::project(project, index, stop); });
}

void ImageReviewWindow::load(Pane& pane, const labelqt::services::ReviewPage* page)
{
    const auto path = page ? page->path : QString{};
    pane.title->setText(page ? page->name : QStringLiteral("-"));
    pane.title->setToolTip(page && page->storage ? (&pane == &m_a ? m_session.originalTitle() : m_session.resultTitle())
                                                 : path);
    if (page && !page->digest.isEmpty() && pane.loadedPath == path && pane.loadedDigest == page->digest) {
        if (&pane == &m_a)
            pane.canvas->setLabels(m_pair.labels());
        updateSizes();
        return;
    }
    pane.loadedPath.clear();
    pane.loadedDigest.clear();
    const bool readable = page && !page->size.isEmpty();
    pane.canvas->display(readable ? QString{} : path, {}, {});
    updateSizes();
    if (readable)
        pane.canvas->setImageLoading(path, {});
    pane.loader.request(
        page, {2048, 3072},
        [this, &pane, digest = page ? page->digest : QByteArray{}](const QString& name, const QImage& image) {
            if (!image.isNull()) {
                pane.loadedPath = name;
                pane.loadedDigest = digest;
            }
            pane.canvas->display(name, image, &pane == &m_a ? m_pair.labels() : QVector<labelqt::core::Label>{});
            updateSizes();
        });
}

void ImageReviewWindow::updateSizes()
{
    m_pair.setImageSizes(m_a.canvas->imageSize(), m_b.canvas->imageSize(), m_a.canvas->viewport()->size());
    refreshTools();
}

void ImageReviewWindow::refreshLabels()
{
    m_a.canvas->setVisibleGroups(m_pair.visibleGroups());
    refreshTools();
}

void ImageReviewWindow::refreshTools()
{
    const bool project = !m_pair.groups().isEmpty();
    const bool available = project && !m_a.canvas->imageSize().isEmpty();
    m_linked->setEnabled(m_pair.ready());
    m_linked->setChecked(m_pair.linked());
    m_warning->setVisible(m_pair.ready() && !m_pair.similarAspect());
    m_showLabels->setVisible(project);
    m_showLabels->setEnabled(available);
    m_showLabels->setChecked(m_pair.showLabels());
    for (QWidget* widget : QList<QWidget*>{m_filter, m_previous, m_counter, m_next})
        widget->setVisible(available && m_pair.showLabels());
    m_previous->setEnabled(m_pair.row() > 0);
    m_next->setEnabled(m_pair.row() + 1 < m_pair.count());
    m_counter->setText(QStringLiteral("%1 / %2").arg(m_pair.row() + 1).arg(m_pair.count()));
}
