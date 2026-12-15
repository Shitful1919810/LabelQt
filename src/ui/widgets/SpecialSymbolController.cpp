#include "SpecialSymbolController.h"

#include "ui/ShortcutUtils.h"
#include "ui/widgets/WorkspaceTools.h"
#include <QApplication>
#include <QFontDatabase>
#include <oclero/qlementine/resources/ResourceInitialization.hpp>
#include <QGraphicsDropShadowEffect>
#include <QInputMethodEvent>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPlainTextEdit>
#include <QScrollBar>
#include <QStyleOptionToolButton>
#include <QStyledItemDelegate>
#include <QToolButton>
#include <algorithm>

using labelqt::core::SpecialSymbol;

QFont specialSymbolFont(QFont base, int pixelSize)
{
    // Qlementine registers Inter itself, but the system style skips its constructor.
    static const bool available = [] {
        if (QFontDatabase::hasFamily(QStringLiteral("Inter")))
            return true;
        oclero::qlementine::resources::initializeResources();
        return QFontDatabase::addApplicationFont(QStringLiteral(":/qlementine/resources/fonts/inter/Inter-Regular.ttf")) >= 0;
    }();
    if (available) {
        auto families = base.families();
        families.prepend(QStringLiteral("Inter"));
        base.setFamilies(families);
    }
    base.setPixelSize(pixelSize);
    return base;
}

QString specialSymbolName(const SpecialSymbol& entry)
{
    if (!entry.name.isEmpty())
        return entry.name;
    // Keep the built-in captions translatable without writing UI strings into personal preferences.
    static const QMap<QString, const char*> names{
        {QStringLiteral("♡"), QT_TRANSLATE_NOOP("SpecialSymbolController", "White heart")},
        {QStringLiteral("♥"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Black heart")},
        {QStringLiteral("※"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Reference mark")},
        {QStringLiteral("「"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Left corner bracket")},
        {QStringLiteral("」"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Right corner bracket")},
        {QStringLiteral("『"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Left white corner bracket")},
        {QStringLiteral("』"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Right white corner bracket")},
        {QStringLiteral("…"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Ellipsis")},
        {QStringLiteral("♪"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Music note")},
        {QStringLiteral("☆"), QT_TRANSLATE_NOOP("SpecialSymbolController", "White star")},
        {QStringLiteral("——"), QT_TRANSLATE_NOOP("SpecialSymbolController", "Dash")},
    };
    const auto* name = names.value(entry.text);
    return name ? SpecialSymbolController::tr(name) : QString{};
}

namespace {
class SymbolButton final : public QToolButton {
public:
    explicit SymbolButton(QWidget* parent) : QToolButton(parent)
    {
        setObjectName("specialSymbolButton");
        setIcon(workspaceui::icon("omega", palette()));
        setIconSize({17, 17});
        setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        setFocusPolicy(Qt::NoFocus);
        setAutoRaise(true);
        setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Fixed);
        setAccessibleName(SpecialSymbolController::tr("Special symbols"));
    }

    QSize minimumSizeHint() const override
    {
        return {32, sizeHint().height()};
    }

    void paintEvent(QPaintEvent*) override
    {
        QStyleOptionToolButton option;
        initStyleOption(&option);
        if (width() < sizeHint().width())
            option.toolButtonStyle = Qt::ToolButtonIconOnly;
        QPainter painter(this);
        style()->drawComplexControl(QStyle::CC_ToolButton, &option, &painter, this);
    }
};

class SymbolDelegate final : public QStyledItemDelegate {
public:
    using QStyledItemDelegate::QStyledItemDelegate;
    void paint(QPainter* painter, const QStyleOptionViewItem& option, const QModelIndex& index) const override
    {
        const auto text = index.data(Qt::UserRole).toString();
        const auto name = index.data(Qt::UserRole + 1).toString();
        const auto shortcut = index.data(Qt::UserRole + 2).toString();
        painter->save();
        auto rect = option.rect.adjusted(4, 1, -4, -1);
        const bool selected = option.state.testFlag(QStyle::State_Selected);
        const auto& palette = option.palette;
        painter->setPen(Qt::NoPen);
        painter->setBrush(selected ? palette.highlight() : palette.base());
        painter->drawRoundedRect(rect, 4, 4);
        painter->setPen((selected ? palette.highlightedText() : palette.text()).color());
        rect.adjust(8, 0, -8, 0);
        const auto fm = option.fontMetrics;
        const int right = std::min(rect.width() / 2, fm.horizontalAdvance(shortcut) + 6);
        painter->setFont(option.font);
        painter->drawText(rect, Qt::AlignVCenter | Qt::AlignRight, fm.elidedText(shortcut, Qt::ElideRight, right));
        rect.adjust(0, 0, -right - 6, 0);
        const auto large = specialSymbolFont(option.font, fm.height());
        const QFontMetrics metrics(large);
        const int width =
            std::min(name.isEmpty() ? rect.width() : rect.width() / 2, std::max(40, metrics.horizontalAdvance(text)));
        painter->setFont(large);
        painter->drawText(QRect(rect.topLeft(), QSize(width, rect.height())), Qt::AlignCenter,
                          metrics.elidedText(text, Qt::ElideRight, width + 1));
        rect.adjust(width + 6, 0, 0, 0);
        painter->setFont(option.font);
        if (rect.width() > 0)
            painter->drawText(rect, Qt::AlignVCenter | Qt::AlignLeft,
                              fm.elidedText(name, Qt::ElideRight, rect.width()));
        painter->restore();
    }
};
} // namespace

// An in-window overlay, not Qt::Popup: a focus transfer would submit the table or canvas editor.
class SpecialSymbolPopup final : public QListWidget {
public:
    SpecialSymbolPopup(QPlainTextEdit* editor, const QVector<SpecialSymbol>& entries) : QListWidget(editor->window())
    {
        setObjectName("specialSymbolPopup");
        setStyleSheet(QStringLiteral("QListWidget#specialSymbolPopup { border: 1px solid palette(mid); "
                                     "border-radius: 6px; background: palette(base); padding: 4px 0; }"));
        auto* shadow = new QGraphicsDropShadowEffect(this);
        shadow->setBlurRadius(16);
        shadow->setOffset(0, 3);
        shadow->setColor(QColor(0, 0, 0, 62));
        setGraphicsEffect(shadow);
        setAccessibleName(SpecialSymbolController::tr("Special symbols"));
        setFocusPolicy(Qt::NoFocus);
        setFocusProxy(editor);
        setMouseTracking(true);
        setAttribute(Qt::WA_NoMousePropagation);
        setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
        setVerticalScrollMode(QAbstractItemView::ScrollPerPixel);
        setItemDelegate(new SymbolDelegate(this));
        setUniformItemSizes(true);
        ensurePolished();
        const int rowHeight = std::max(34, fontMetrics().height() + 12);
        int desiredWidth = 250;
        for (const auto& entry : entries) {
            const auto name = specialSymbolName(entry);
            const auto key = entry.shortcut.toString(QKeySequence::NativeText);
            const auto description = QStringList{entry.text, name, key}.join("  ").trimmed();
            auto* item = new QListWidgetItem(description, this);
            item->setData(Qt::UserRole, entry.text);
            item->setData(Qt::UserRole + 1, name);
            item->setData(Qt::UserRole + 2, key);
            item->setToolTip(Qt::convertFromPlainText(description));
            item->setSizeHint({0, rowHeight});
            desiredWidth = std::max(desiredWidth, 100 + fontMetrics().horizontalAdvance(name + key));
        }
        setCurrentRow(0);
        auto* host = parentWidget();
        const QRect caret(editor->viewport()->mapTo(host, editor->cursorRect().topLeft()), editor->cursorRect().size());
        const int wanted = std::min(count(), 10) * rowHeight + contentsMargins().top() + contentsMargins().bottom();
        const int below = host->height() - caret.bottom() - 7;
        const int above = caret.top() - 6;
        const bool down = below >= wanted || below >= above;
        const int h = std::min(host->height(), std::max(rowHeight + 4, std::min(wanted, down ? below : above)));
        const int w = std::min(host->width(), std::min(desiredWidth, 440));
        setGeometry(std::clamp(caret.left(), 0, std::max(0, host->width() - w - 6)),
                    std::clamp(down ? caret.bottom() + 6 : caret.top() - 6 - h, 0, host->height() - h), w, h);
    }

protected:
    void mouseMoveEvent(QMouseEvent* event) override
    {
        QListWidget::mouseMoveEvent(event);
        if (event->buttons() != Qt::NoButton)
            return;
        const auto hovered = indexAt(event->position().toPoint());
        if (hovered.isValid() && hovered != currentIndex())
            setCurrentIndex(hovered);
    }
};

SpecialSymbolController::SpecialSymbolController(QWidget* parent) : QObject(parent), m_button(new SymbolButton(parent))
{
    connect(m_button, &QToolButton::clicked, this, &SpecialSymbolController::toggle);
    setPreferences({});
}

SpecialSymbolController::~SpecialSymbolController()
{
    dismiss();
}

void SpecialSymbolController::setPreferences(const labelqt::core::AppPreferences& preferences)
{
    dismiss();
    const auto values = preferences.values();
    m_entries = values.specialSymbols;
    m_picker = values.symbolPickerShortcut;
    auto caption = tr("Special symbols");
    if (!m_picker.isEmpty())
        caption += "   " + m_picker.toString(QKeySequence::NativeText);
    m_button->setText(caption);
    m_button->setToolTip(m_entries.isEmpty() ? tr("Add symbols in Preferences.") : caption);
    m_button->setEnabled(!m_entries.isEmpty());
}

QToolButton* SpecialSymbolController::button() const
{
    return m_button;
}

void SpecialSymbolController::attach(QPlainTextEdit* editor)
{
    editor->installEventFilter(this);
    if (!m_target || editor->hasFocus()) {
        m_target = editor;
        m_button->setFocusProxy(editor);
    }
    const auto invalidate = [this, editor] {
        if (m_target == editor)
            dismiss();
    };
    connect(editor, &QPlainTextEdit::cursorPositionChanged, this, invalidate);
    connect(editor, &QPlainTextEdit::textChanged, this, invalidate);
    connect(editor, &QPlainTextEdit::selectionChanged, this, invalidate);
    connect(editor->verticalScrollBar(), &QScrollBar::valueChanged, this, invalidate);
    connect(editor->horizontalScrollBar(), &QScrollBar::valueChanged, this, invalidate);
    connect(editor, &QObject::destroyed, this, [this] {
        if (!m_target)
            dismiss();
    });
}

bool SpecialSymbolController::contains(const QWidget* widget) const
{
    return widget && (widget == m_button || (m_popup && (widget == m_popup || m_popup->isAncestorOf(widget))));
}

bool SpecialSymbolController::editable() const
{
    return m_target && m_target->isVisible() && m_target->isEnabled() && !m_target->isReadOnly() && !m_composing &&
           !m_entries.isEmpty();
}

void SpecialSymbolController::dismiss()
{
    if (!m_popup)
        return;
    qApp->removeEventFilter(this);
    auto* popup = m_popup.data();
    m_popup.clear();
    popup->setObjectName({});
    // Hiding a widget with a focus proxy can also clear focus from the live editor.
    popup->setFocusProxy(nullptr);
    popup->hide();
    popup->deleteLater();
}

void SpecialSymbolController::toggle()
{
    if (m_popup)
        return dismiss();
    if (!editable())
        return;
    m_target->setFocus(Qt::ShortcutFocusReason);
    if (!editable() || !m_target->hasFocus())
        return;
    m_popup = new SpecialSymbolPopup(m_target, m_entries);
    connect(m_popup, &QObject::destroyed, this, [this] {
        if (!m_popup)
            qApp->removeEventFilter(this);
    });
    connect(m_popup, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (m_popup)
            insert(m_popup->row(item));
    });
    m_popup->show();
    m_popup->raise();
    qApp->installEventFilter(this);
}

void SpecialSymbolController::insert(int index)
{
    dismiss();
    if (!editable() || !m_target->hasFocus() || index < 0 || index >= m_entries.size())
        return;
    // Keep an explicit insertion separate from preceding typing in the editor's undo history.
    auto cursor = m_target->textCursor();
    cursor.beginEditBlock();
    cursor.insertText(m_entries.at(index).text);
    cursor.endEditBlock();
    if (m_target)
        m_target->ensureCursorVisible();
}

bool SpecialSymbolController::handleKey(QKeyEvent* event)
{
    const bool press = event->type() == QEvent::KeyPress;
    const auto key =
        labelqt::core::AppPreferences::normalizedSymbolKey(labelqt::ui::normalizedShortcutKeyCombination(*event));
    const auto matches = [key](const QKeySequence& sequence) {
        return !sequence.isEmpty() && labelqt::core::AppPreferences::normalizedSymbolKey(sequence[0]) == key;
    };
    if (m_popup && key.keyboardModifiers() == Qt::NoModifier) {
        const int row = m_popup->currentRow();
        const int count = m_popup->count();
        switch (key.key()) {
        case Qt::Key_Up:
        case Qt::Key_Down:
            if (press)
                m_popup->setCurrentRow((row + count + (key.key() == Qt::Key_Up ? -1 : 1)) % count);
            return true;
        case Qt::Key_Return:
            if (press)
                insert(row);
            return true;
        case Qt::Key_Escape:
            if (press)
                dismiss();
            return true;
        default:
            break;
        }
    }
    if (matches(m_picker)) {
        if (press && !event->isAutoRepeat())
            toggle();
        return true;
    }
    for (int i = 0; i < m_entries.size(); ++i) {
        if (matches(m_entries.at(i).shortcut)) {
            if (press && !event->isAutoRepeat())
                insert(i);
            return true;
        }
    }
    if (press && key.key() != Qt::Key_Alt && key.key() != Qt::Key_Shift && key.key() != Qt::Key_Control &&
        key.key() != Qt::Key_Meta)
        dismiss();
    return false;
}

bool SpecialSymbolController::eventFilter(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    if (m_popup) {
        if (type == QEvent::MouseButtonPress || type == QEvent::MouseButtonDblClick) {
            if (auto* widget = qobject_cast<QWidget*>(watched); widget && !contains(widget)) {
                const bool inEditor = m_target && (widget == m_target || m_target->isAncestorOf(widget));
                dismiss();
                return !inEditor;
            }
        }
        if (watched == m_popup->parentWidget() && (type == QEvent::WindowDeactivate || type == QEvent::Resize))
            dismiss();
    }
    if (type == QEvent::FocusIn && !m_popup) {
        if (auto* editor = qobject_cast<QPlainTextEdit*>(watched)) {
            m_target = editor;
            m_button->setFocusProxy(editor);
            m_composing = false;
        }
    }
    if (watched != m_target)
        return false;
    if (type == QEvent::FocusOut || type == QEvent::Hide || type == QEvent::Move || type == QEvent::Resize ||
        type == QEvent::EnabledChange || type == QEvent::ReadOnlyChange)
        dismiss();
    if (type == QEvent::InputMethod) {
        m_composing = !static_cast<QInputMethodEvent*>(event)->preeditString().isEmpty();
        dismiss();
    }
    if ((type == QEvent::ShortcutOverride || type == QEvent::KeyPress) && editable() && m_target->hasFocus() &&
        !QApplication::activePopupWidget() &&
        !static_cast<QKeyEvent*>(event)->modifiers().testFlag(Qt::GroupSwitchModifier) &&
        handleKey(static_cast<QKeyEvent*>(event))) {
        event->accept();
        return true;
    }
    return false;
}
