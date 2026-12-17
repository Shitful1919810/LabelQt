#include "ui/labeltable/LabelEditDelegates.h"

#include "ui/widgets/WorkspaceTools.h"
#include <QAbstractItemModel>
#include <QApplication>
#include <QComboBox>
#include <QEvent>
#include <QKeyEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPointer>
#include <QStyle>
#include <QTextCursor>
#include <QTimer>

#include <algorithm>
#include <utility>

namespace {
constexpr int groupPopupDelayMs = 120;
constexpr int textCellVerticalPadding = 8;
constexpr char textEditorCommittedProperty[] = "labelqt.textEditorCommitted";

bool markEditorCommitted(QPlainTextEdit* editor)
{
    if (editor == nullptr || editor->property(textEditorCommittedProperty).toBool()) {
        return false;
    }
    editor->setProperty(textEditorCommittedProperty, true);
    return true;
}

} // namespace

QString LabelTextDelegate::displayText(const QVariant& value, const QLocale& locale) const
{
    // Qt converts newlines to line separators for the item view's text layout.
    if (m_preserveLineBreaks)
        return QStyledItemDelegate::displayText(value, locale);
    return value.toString().replace(QLatin1Char('\n'), QLatin1Char(' '));
}

LabelTextDelegate::LabelTextDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void LabelTextDelegate::setCommitShortcut(QKeySequence shortcut)
{
    if (!shortcut.isEmpty()) {
        m_commitShortcut = std::move(shortcut);
    }
}

void LabelTextDelegate::setMaximumTextRows(int rows)
{
    m_maximumTextRows = std::max(1, rows);
}

int LabelTextDelegate::maximumTextHeight(const QFontMetrics& metrics) const
{
    return metrics.lineSpacing() * m_maximumTextRows + textCellVerticalPadding;
}

QWidget* LabelTextDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex& index) const
{
    auto* editor = new QPlainTextEdit(parent);
    editor->setFrameShape(QFrame::NoFrame);
    editor->setTabChangesFocus(true);
    editor->installEventFilter(const_cast<LabelTextDelegate*>(this));
    m_editingIndex = index;
    m_editor = editor;
    emit editorCreated(editor);
    connect(editor, &QPlainTextEdit::textChanged, this, [this, editor] {
        if (m_editor == editor && m_editingIndex.isValid())
            emit editorTextChanged(m_editingIndex, editor->toPlainText());
    });
    QTimer::singleShot(0, this, [this, active = m_editor] {
        if (active && active == m_editor && m_editingIndex.isValid())
            emit editorHeightHintChanged(m_editingIndex, maximumTextHeight(active->fontMetrics()));
    });
    return editor;
}

void LabelTextDelegate::updateEditorGeometry(QWidget* editor, const QStyleOptionViewItem& option,
                                             const QModelIndex&) const
{
    editor->setGeometry(option.rect);
}

void LabelTextDelegate::destroyEditor(QWidget* editor, const QModelIndex& index) const
{
    QStyledItemDelegate::destroyEditor(editor, index);
    if (m_editor != editor)
        return;
    const auto previous = m_editingIndex;
    m_editor.clear();
    m_editingIndex = QPersistentModelIndex();
    if (previous.isValid()) {
        emit editorTextPreviewFinished(previous);
        // FocusOut precedes the mouse press on the destination row. Keep its hit area stable.
        QTimer::singleShot(0, this, [this, previous] {
            if (previous.isValid() && previous != m_editingIndex)
                emit editorHeightHintChanged(previous, 0);
        });
    }
}

void LabelTextDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    auto* textEdit = qobject_cast<QPlainTextEdit*>(editor);
    if (textEdit == nullptr) {
        return;
    }

    textEdit->setPlainText(index.data(Qt::EditRole).toString());
    const QPointer<QPlainTextEdit> guardedEditor(textEdit);
    QTimer::singleShot(0, textEdit, [guardedEditor]() {
        if (guardedEditor != nullptr) {
            QTextCursor cursor = guardedEditor->textCursor();
            cursor.movePosition(QTextCursor::End);
            guardedEditor->setTextCursor(cursor);
        }
    });
}

void LabelTextDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    auto* textEdit = qobject_cast<QPlainTextEdit*>(editor);
    if (textEdit == nullptr) {
        return;
    }

    model->setData(index, textEdit->toPlainText(), Qt::EditRole);
}

QSize LabelTextDelegate::sizeHint(const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QSize size = QStyledItemDelegate::sizeHint(option, index);
    const int maximumHeight = maximumTextHeight(option.fontMetrics);
    size.setHeight(index == m_editingIndex ? maximumHeight : std::min(size.height(), maximumHeight));
    return size;
}

bool LabelTextDelegate::eventFilter(QObject* object, QEvent* event)
{
    auto* editor = qobject_cast<QPlainTextEdit*>(object);
    if (editor == nullptr) {
        return QStyledItemDelegate::eventFilter(object, event);
    }

    if (event->type() == QEvent::FocusOut) {
        if (markEditorCommitted(editor)) {
            emit commitData(editor);
            emit closeEditor(editor);
        }
        return false;
    }

    if (event->type() == QEvent::KeyPress) {
        const auto* keyEvent = static_cast<QKeyEvent*>(event);
        const QKeySequence pressedKey(keyEvent->keyCombination());
        if (pressedKey.matches(m_commitShortcut) == QKeySequence::ExactMatch) {
            if (markEditorCommitted(editor)) {
                emit commitData(editor);
                emit closeEditor(editor);
            }
            return true;
        }
        if (keyEvent->key() == Qt::Key_Escape) {
            emit closeEditor(editor, QAbstractItemDelegate::RevertModelCache);
            return true;
        }
    }

    return QStyledItemDelegate::eventFilter(object, event);
}

LabelGroupDelegate::LabelGroupDelegate(QObject* parent) : QStyledItemDelegate(parent) {}

void LabelGroupDelegate::setGroups(QStringList groups, QVector<labelqt::core::LabelGroupStyle> groupStyles)
{
    m_groups = std::move(groups);
    m_groupStyles = std::move(groupStyles);
}

QWidget* LabelGroupDelegate::createEditor(QWidget* parent, const QStyleOptionViewItem&, const QModelIndex&) const
{
    auto* comboBox = new QComboBox(parent);
    comboBox->addItems(m_groups);
    for (int i = 0; i < comboBox->count() && i < m_groupStyles.size(); ++i) {
        const QColor color = m_groupStyles.at(i).groupColor;
        if (color.isValid()) {
            comboBox->setItemData(i, color, Qt::ForegroundRole);
        }
    }
    connect(comboBox, &QComboBox::activated, this, [delegate = const_cast<LabelGroupDelegate*>(this), comboBox]() {
        emit delegate->commitData(comboBox);
        emit delegate->closeEditor(comboBox);
    });
    const QPointer<QComboBox> guardedComboBox(comboBox);
    QTimer::singleShot(groupPopupDelayMs, comboBox, [guardedComboBox]() {
        if (guardedComboBox != nullptr) {
            guardedComboBox->showPopup();
        }
    });
    return comboBox;
}

void LabelGroupDelegate::setEditorData(QWidget* editor, const QModelIndex& index) const
{
    auto* comboBox = qobject_cast<QComboBox*>(editor);
    if (comboBox == nullptr) {
        return;
    }

    comboBox->setCurrentText(index.data(Qt::EditRole).toString());
}

void LabelGroupDelegate::setModelData(QWidget* editor, QAbstractItemModel* model, const QModelIndex& index) const
{
    auto* comboBox = qobject_cast<QComboBox*>(editor);
    if (comboBox == nullptr) {
        return;
    }

    model->setData(index, comboBox->currentText(), Qt::EditRole);
}

void LabelGroupDelegate::paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const
{
    QStyleOptionViewItem itemOption(option);
    initStyleOption(&itemOption, index);
    const QString text = itemOption.text;
    itemOption.text.clear();

    const QWidget* widget = itemOption.widget;
    QStyle* style = widget != nullptr ? widget->style() : QApplication::style();
    style->drawControl(QStyle::CE_ItemViewItem, &itemOption, painter, widget);

    auto rect = style->subElementRect(QStyle::SE_ItemViewItemText, &itemOption, widget);
    const auto group = m_groups.indexOf(text);
    painter->save();
    painter->setFont(itemOption.font);
    if (group >= 0 && group < m_groupStyles.size() && rect.width() >= 32) {
        workspaceui::drawGroupMarker(*painter, QRectF(rect.left() + 2, rect.center().y() - 3, 8, 8),
                                     m_groupStyles.at(group));
        rect.adjust(12, 0, 0, 0);
    }
    const auto role = itemOption.state.testFlag(QStyle::State_Selected) ? QPalette::HighlightedText : QPalette::Text;
    painter->setPen(option.palette.color(role));
    painter->drawText(rect, Qt::AlignCenter, itemOption.fontMetrics.elidedText(text, Qt::ElideRight, rect.width()));
    painter->restore();
}
