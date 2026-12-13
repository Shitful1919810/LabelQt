#include "ui/project/ImageRenamePreviewWidget.h"

#include "services/project/ProjectImageRenameService.h"

#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QMimeData>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRegularExpression>
#include <QSizePolicy>
#include <QSpinBox>
#include <QSyntaxHighlighter>
#include <QTextCharFormat>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace {

class SingleLinePatternEdit final : public QPlainTextEdit {
public:
    explicit SingleLinePatternEdit(QWidget* parent = nullptr) : QPlainTextEdit(parent)
    {
        setLineWrapMode(QPlainTextEdit::NoWrap);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setTabChangesFocus(true);
        setFixedHeight(fontMetrics().lineSpacing() + 14);
    }

    QSize sizeHint() const override
    {
        QSize size = QPlainTextEdit::sizeHint();
        size.setHeight(fontMetrics().lineSpacing() + 14);
        return size;
    }

protected:
    void keyPressEvent(QKeyEvent* event) override
    {
        if (event != nullptr && (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter)) {
            event->accept();
            return;
        }
        QPlainTextEdit::keyPressEvent(event);
        stripLineBreaks();
    }

    void insertFromMimeData(const QMimeData* source) override
    {
        if (source == nullptr) {
            return;
        }
        insertPlainText(source->text().replace(QRegularExpression(QStringLiteral(R"(\s*\R\s*)")), QString()));
        stripLineBreaks();
    }

private:
    void stripLineBreaks()
    {
        const QString text = toPlainText();
        if (!text.contains(QLatin1Char('\n')) && !text.contains(QLatin1Char('\r'))) {
            return;
        }
        const int position = textCursor().position();
        QString singleLineText = text;
        singleLineText.replace(QLatin1Char('\n'), QString());
        singleLineText.replace(QLatin1Char('\r'), QString());
        setPlainText(singleLineText);
        QTextCursor cursor = textCursor();
        cursor.setPosition(std::min(position, static_cast<int>(singleLineText.size())));
        setTextCursor(cursor);
    }
};

class RenamePatternHighlighter final : public QSyntaxHighlighter {
public:
    explicit RenamePatternHighlighter(QTextDocument* document) : QSyntaxHighlighter(document)
    {
        m_validFormat.setForeground(QColor(50, 180, 90));
        m_validFormat.setFontWeight(QFont::DemiBold);
        m_invalidFormat.setForeground(QColor(220, 60, 60));
        m_invalidFormat.setUnderlineStyle(QTextCharFormat::WaveUnderline);
        m_invalidFormat.setUnderlineColor(QColor(220, 60, 60));
    }

protected:
    void highlightBlock(const QString& text) override
    {
        const labelqt::services::ProjectImageRenamePatternAnalysis analysis =
            labelqt::services::ProjectImageRenameService::analyzePattern(text);
        for (const labelqt::services::ProjectImageRenamePatternSpan& span : analysis.spans) {
            setFormat(static_cast<int>(span.start), static_cast<int>(span.length),
                      span.valid ? m_validFormat : m_invalidFormat);
        }
    }

private:
    QTextCharFormat m_validFormat;
    QTextCharFormat m_invalidFormat;
};

} // namespace

ImageRenamePreviewWidget::ImageRenamePreviewWidget(const labelqt::services::PageManagementDraft& draft, QWidget* parent)
    : QWidget(parent), m_draft(draft)
{
    buildUi();
}

ImageRenamePreviewWidget::~ImageRenamePreviewWidget()
{
    for (QObject* child : findChildren<QObject*>())
        disconnect(child, nullptr, this, nullptr);
}

void ImageRenamePreviewWidget::setTargetImageIndexes(QVector<int> imageIndexes)
{
    if (m_targetImageIndexes == imageIndexes) {
        return;
    }

    m_targetImageIndexes = std::move(imageIndexes);
    updatePreview();
}

void ImageRenamePreviewWidget::buildUi()
{
    auto* rootLayout = new QVBoxLayout(this);
    rootLayout->setContentsMargins(0, 0, 0, 0);
    rootLayout->setSpacing(8);

    m_patternEdit = new SingleLinePatternEdit(this);
    new RenamePatternHighlighter(m_patternEdit->document());
    m_patternEdit->setPlainText(QStringLiteral("{index:03}"));
    m_patternEdit->setPlaceholderText(tr("Supported: {index}, {index:03}, {stem}"));
    m_startIndexSpinBox = new QSpinBox(this);
    m_startIndexSpinBox->setRange(0, 999999);
    m_startIndexSpinBox->setValue(1);
    m_startIndexSpinBox->setMaximumWidth(130);

    m_statusLabel = new QLabel(this);
    m_statusLabel->setWordWrap(true);

    m_actionButton = new QPushButton(tr("Add to pending"), this);
    m_actionButton->setMinimumWidth(160);
    connect(m_actionButton, &QPushButton::clicked, this, [this]() { emit renameQueued(m_incoming); });

    rootLayout->addWidget(new QLabel(tr("File name pattern"), this));
    rootLayout->addWidget(m_patternEdit);
    auto* tokens = new QHBoxLayout;
    for (auto token : {QStringLiteral("{index}"), QStringLiteral("{index:03}"), QStringLiteral("{stem}")}) {
        auto* insert = new QToolButton(this);
        insert->setText(token);
        insert->setAutoRaise(true);
        tokens->addWidget(insert);
        connect(insert, &QToolButton::clicked, this, [this, token] {
            m_patternEdit->insertPlainText(token);
            m_patternEdit->setFocus();
        });
    }
    tokens->addStretch();
    rootLayout->addLayout(tokens);
    auto* index = new QHBoxLayout;
    index->addWidget(new QLabel(tr("Start index"), this));
    index->addStretch();
    index->addWidget(m_startIndexSpinBox);
    rootLayout->addLayout(index);
    auto* hint = new QLabel(tr("Keep the original extension. Missing pages use the matched file's extension."), this);
    hint->setWordWrap(true);
    rootLayout->addWidget(hint);
    rootLayout->addSpacing(10);
    rootLayout->addWidget(m_statusLabel);
    rootLayout->addWidget(m_actionButton);

    setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Maximum);

    connect(m_patternEdit, &QPlainTextEdit::textChanged, this, &ImageRenamePreviewWidget::updatePreview);
    connect(m_startIndexSpinBox, &QSpinBox::valueChanged, this, &ImageRenamePreviewWidget::updatePreview);
}

void ImageRenamePreviewWidget::updatePreview()
{
    m_incoming = m_targetImageIndexes.isEmpty()
                     ? labelqt::services::ProjectImageRenamePlan{}
                     : labelqt::services::ProjectImageRenameService::createPlan(m_draft.project(), options());
    const auto plan = m_draft.preview(m_incoming);
    const bool queued = plan == m_draft.pending() && plan.hasChanges();
    m_actionButton->setEnabled(!queued && plan.isValid() && m_incoming.hasChanges());
    const auto changes = std::ranges::count_if(plan.items, [](const auto& item) { return item.isChanged(); });
    const auto summary = tr("Selected: %1; pending result: %2").arg(m_targetImageIndexes.size()).arg(changes);
    m_statusLabel->setText(queued                                             ? tr("Queued until you click OK.")
                           : plan.isValid() || m_targetImageIndexes.isEmpty() ? summary
                                                                              : plan.error);
    emit previewChanged(plan);
}

labelqt::services::ProjectImageRenameOptions ImageRenamePreviewWidget::options() const
{
    return {
        m_patternEdit == nullptr ? QString() : m_patternEdit->toPlainText(),
        m_startIndexSpinBox == nullptr ? 1 : m_startIndexSpinBox->value(),
        m_targetImageIndexes,
    };
}
