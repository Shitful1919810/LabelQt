#include "SpecialSymbolEditorWidget.h"
#include "ui/widgets/SpecialSymbolController.h"
#include "ui/widgets/ThemeManager.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QHeaderView>
#include <QKeySequenceEdit>
#include <QLabel>
#include <QMessageBox>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyledItemDelegate>
#include <QTableWidget>
#include <QToolButton>
#include <QVBoxLayout>

using namespace labelqt::core;

namespace {
enum Column { Symbol, Name, Shortcut, Columns };

QKeySequenceEdit* keyEditor(QWidget* parent)
{
    auto* editor = new QKeySequenceEdit(parent);
    editor->setMaximumSequenceLength(1);
    editor->setClearButtonEnabled(true);
    return editor;
}

class EntryDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    QWidget* createEditor(QWidget* parent, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        if (index.column() == Shortcut) {
            auto* editor = keyEditor(parent);
            auto* delegate = const_cast<EntryDelegate*>(this);
            connect(editor, &QKeySequenceEdit::editingFinished, delegate, [delegate, editor] {
                if (editor->hasFocus())
                    emit delegate->commitData(editor);
            });
            return editor;
        }
        auto* editor = QStyledItemDelegate::createEditor(parent, option, index);
        if (editor && index.column() == Symbol)
            editor->setFont(labelqt::ui::specialSymbolFont(option.font, option.fontMetrics.height() + 2));
        return editor;
    }
    void initStyleOption(QStyleOptionViewItem* option, const QModelIndex& index) const override
    {
        QStyledItemDelegate::initStyleOption(option, index);
        if (index.column() == Symbol) {
            option->font = labelqt::ui::specialSymbolFont(option->font, option->fontMetrics.height() + 2);
            option->fontMetrics = QFontMetrics(option->font);
        }
        if (index.column() == Name && option->text.isEmpty())
            option->text = specialSymbolName({index.siblingAtColumn(Symbol).data().toString(), {}, {}});
        if (index.column() == Shortcut) {
            const auto shortcut = index.data(Qt::EditRole).value<QKeySequence>();
            option->text = shortcut.isEmpty() ? SpecialSymbolEditorWidget::tr("Not set")
                                              : shortcut.toString(QKeySequence::NativeText);
        }
    }
};
} // namespace

SpecialSymbolEditorWidget::SpecialSymbolEditorWidget(QWidget* parent) : QWidget(parent)
{
    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    auto* binding = new QHBoxLayout;
    binding->addWidget(new QLabel(tr("Open symbol list")), 1);
    m_picker = keyEditor(this);
    m_picker->setObjectName("symbolPickerShortcut");
    binding->addWidget(m_picker);
    layout->addLayout(binding);
    layout->addWidget(workspaceui::divider(this, Qt::Horizontal));
    auto* toolbar = new QHBoxLayout;
    toolbar->addWidget(new QLabel(tr("Symbol library")), 1);
    auto* add = workspaceui::tool(this, "plus", tr("Add"), true);
    auto* remove = workspaceui::tool(this, "trash-2", tr("Remove"));
    auto* up = workspaceui::tool(this, "chevron-up", tr("Move up"));
    auto* down = workspaceui::tool(this, "chevron-down", tr("Move down"));
    add->setObjectName("addSymbol");
    remove->setObjectName("removeSymbol");
    up->setObjectName("moveSymbolUp");
    down->setObjectName("moveSymbolDown");
    toolbar->addWidget(add);
    toolbar->addWidget(remove);
    toolbar->addWidget(workspaceui::divider(this));
    toolbar->addWidget(up);
    toolbar->addWidget(down);
    layout->addLayout(toolbar);
    m_table = new QTableWidget(0, Columns, this);
    m_table->setObjectName("specialSymbols");
    auto* delegate = new EntryDelegate(m_table);
    m_table->setItemDelegate(delegate);
    m_table->setHorizontalHeaderLabels({tr("Symbol"), tr("Name (optional)"), tr("Insert shortcut")});
    m_table->setSelectionBehavior(QAbstractItemView::SelectRows);
    m_table->setSelectionMode(QAbstractItemView::SingleSelection);
    m_table->setShowGrid(false);
    m_table->setAlternatingRowColors(true);
    m_table->verticalHeader()->hide();
    m_table->verticalHeader()->setDefaultSectionSize(std::max(36, fontMetrics().height() + 14));
    m_table->horizontalHeader()->setSectionResizeMode(Name, QHeaderView::Stretch);
    m_table->setColumnWidth(Symbol, 120);
    m_table->setColumnWidth(Shortcut, std::max(190, fontMetrics().horizontalAdvance(tr("Insert shortcut")) + 24));
    layout->addWidget(m_table, 1);
    auto* reset = workspaceui::tool(this, "history", tr("Restore default symbols"), true);
    layout->addWidget(reset, 0, Qt::AlignLeft);

    const auto refresh = [this, add, remove, up, down] {
        const int row = m_table->currentRow();
        add->setEnabled(m_table->rowCount() < maxSpecialSymbols);
        remove->setEnabled(row >= 0);
        up->setEnabled(row > 0);
        down->setEnabled(row >= 0 && row + 1 < m_table->rowCount());
    };
    connect(m_table, &QTableWidget::currentCellChanged, this, refresh);
    connect(this, &SpecialSymbolEditorWidget::changed, this, refresh);
    connect(m_picker, &QKeySequenceEdit::keySequenceChanged, this, &SpecialSymbolEditorWidget::changed);
    connect(m_table, &QTableWidget::cellChanged, this, [this](int row, int column) {
        if (column == Symbol)
            m_table->update(m_table->model()->index(row, Name));
        emit changed();
    });
    connect(add, &QToolButton::clicked, this, [this, delegate] {
        const int row = m_table->rowCount();
        {
            QSignalBlocker blocker(m_table);
            appendEntry({});
        }
        m_table->setCurrentCell(row, Symbol);
        // Only discard the temporary row. Clearing an existing symbol must never delete it.
        const QPersistentModelIndex pending(m_table->currentIndex());
        connect(
            delegate, &QAbstractItemDelegate::closeEditor, this,
            [this, pending] {
                if (pending.isValid() && pending.data().toString().trimmed().isEmpty()) {
                    m_table->removeRow(pending.row());
                    emit changed();
                }
            },
            Qt::SingleShotConnection);
        m_table->editItem(m_table->currentItem());
        emit changed();
    });
    connect(remove, &QToolButton::clicked, this, [this] {
        m_table->removeRow(m_table->currentRow());
        emit changed();
    });
    auto* deleteRow = new QShortcut(Qt::Key_Delete, m_table, remove, &QToolButton::click, Qt::WidgetShortcut);
    deleteRow->setAutoRepeat(false);
    connect(up, &QToolButton::clicked, this, [this] { moveRow(-1); });
    connect(down, &QToolButton::clicked, this, [this] { moveRow(1); });
    connect(reset, &QToolButton::clicked, this, [this] {
        if (QMessageBox::question(this, tr("Restore default symbols"),
                                  tr("Replace all symbols and their shortcuts with the defaults?"),
                                  QMessageBox::Yes | QMessageBox::No, QMessageBox::No) == QMessageBox::Yes)
            setEntries(defaultSpecialSymbols());
    });
}

void SpecialSymbolEditorWidget::moveRow(int delta)
{
    const int row = m_table->currentRow();
    const int dest = row + delta;
    if (row < 0 || dest < 0 || dest >= m_table->rowCount())
        return;
    {
        QSignalBlocker blocker(m_table);
        for (int col = 0; col < Columns; ++col) {
            auto* item = m_table->takeItem(row, col);
            m_table->setItem(row, col, m_table->takeItem(dest, col));
            m_table->setItem(dest, col, item);
        }
    }
    m_table->setCurrentCell(dest, Symbol);
    emit changed();
}

void SpecialSymbolEditorWidget::appendEntry(const SpecialSymbol& entry)
{
    const int row = m_table->rowCount();
    m_table->insertRow(row);
    auto* text = new QTableWidgetItem(entry.text);
    text->setTextAlignment(Qt::AlignCenter);
    m_table->setItem(row, Symbol, text);
    m_table->setItem(row, Name, new QTableWidgetItem(entry.name));
    auto* shortcut = new QTableWidgetItem;
    shortcut->setData(Qt::EditRole, entry.shortcut);
    m_table->setItem(row, Shortcut, shortcut);
}

void SpecialSymbolEditorWidget::setEntries(const QVector<SpecialSymbol>& entries)
{
    {
        QSignalBlocker blocker(m_table);
        m_table->setRowCount(0);
        for (const auto& entry : entries)
            appendEntry(entry);
    }
    emit changed();
}

void SpecialSymbolEditorWidget::load(const AppPreferencesValues& values)
{
    m_picker->setKeySequence(values.symbolPickerShortcut);
    setEntries(values.specialSymbols);
}

void SpecialSymbolEditorWidget::writeTo(AppPreferencesValues& values) const
{
    values.symbolPickerShortcut = m_picker->keySequence();
    values.specialSymbols.clear();
    for (int row = 0; row < m_table->rowCount(); ++row) {
        values.specialSymbols.append(
            SpecialSymbol{m_table->item(row, Symbol)->text(), m_table->item(row, Name)->text(),
                          m_table->item(row, Shortcut)->data(Qt::EditRole).value<QKeySequence>()});
    }
}

QString SpecialSymbolEditorWidget::validationError(const AppPreferences& draft) const
{
    const auto values = draft.values();
    for (int row = 0; row < values.specialSymbols.size(); ++row) {
        if (!values.specialSymbols.at(row).isValid())
            return tr("Row %1: enter a non-empty single-line symbol (up to 64 characters) and a name up to 80 "
                      "characters.")
                .arg(row + 1);
    }
    const auto invalid = draft.invalidSymbolShortcuts();
    if (invalid.isEmpty())
        return {};
    const int row = invalid.first();
    const auto key = row < 0 ? values.symbolPickerShortcut : values.specialSymbols.at(row).shortcut;
    const auto target = row < 0 ? tr("Open symbol list") : tr("Row %1").arg(row + 1);
    return tr("%1: %2 is reserved or already in use. Choose another combination or a function key.")
        .arg(target, key.toString(QKeySequence::NativeText));
}
