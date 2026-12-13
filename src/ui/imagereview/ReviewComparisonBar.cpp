#include "ReviewComparisonBar.h"
#include "services/imagereview/ImageReviewPair.h"
#include "ui/ShortcutUtils.h"
#include "ui/widgets/WorkspaceTools.h"

#include <QApplication>
#include <QComboBox>
#include <QFocusEvent>
#include <QHBoxLayout>
#include <QToolButton>

using labelqt::services::ImageReviewPair;

ReviewComparisonBar::ReviewComparisonBar(ImageReviewPair& pair, QWidget* parent) : QWidget(parent), m_pair(pair)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->setSpacing(2);
    m_hold = workspaceui::tool(this, "eye", {}, true);
    m_hold->setObjectName("reviewHold");
    m_swap = workspaceui::tool(this, "arrow-left-right", {});
    m_swap->setObjectName("reviewSwitch");
    layout->addWidget(m_hold);
    layout->addWidget(m_swap);
    connect(m_swap, &QToolButton::clicked, this, [this] {
        cancelHold();
        m_pair.setOriginalPinned(!m_pair.originalPinned());
    });
    connect(m_hold, &QToolButton::pressed, this, [this] { m_pair.setPeeking(true); });
    connect(m_hold, &QToolButton::released, this, [this] { m_pair.setPeeking(m_keyDown); });
    connect(&pair, &ImageReviewPair::comparisonChanged, this, &ReviewComparisonBar::updateButtons);
    connect(&pair, &ImageReviewPair::linkChanged, this, [this] {
        if (!m_pair.ready())
            cancelHold();
        m_hold->setEnabled(m_pair.ready());
    });
    m_hold->setEnabled(pair.ready());
    updateButtons();

    // Watch only this dialog and its focused child. Hiding a canvas on press may transfer focus before release.
    parent->installEventFilter(this);
    connect(qApp, &QApplication::focusChanged, this, [this, parent](QWidget* previous, QWidget* current) {
        if (previous && previous != parent && previous->window() == parent)
            previous->removeEventFilter(this);
        if (current && current != parent && current->window() == parent)
            current->installEventFilter(this);
    });
}

ReviewComparisonBar::~ReviewComparisonBar()
{
    disconnect(m_hold, nullptr, this, nullptr);
    disconnect(m_swap, nullptr, this, nullptr);
}

void ReviewComparisonBar::setShortcut(const QKeySequence& shortcut)
{
    cancelHold();
    m_shortcut = shortcut;
    updateButtons();
}

void ReviewComparisonBar::updateButtons()
{
    const bool original = m_pair.originalPinned();
    const auto hold = original ? QCoreApplication::translate("ImageReviewPage", "Hold for result")
                               : QCoreApplication::translate("ImageReviewPage", "Hold for original");
    const auto swap = original ? QCoreApplication::translate("ImageReviewPage", "Show result")
                               : QCoreApplication::translate("ImageReviewPage", "Show original");
    m_hold->setText(hold);
    m_hold->setAccessibleName(hold);
    m_hold->setToolTip(m_shortcut.isEmpty() ? hold : hold + " (" + m_shortcut.toString(QKeySequence::NativeText) + ")");
    m_swap->setText(swap);
    m_swap->setToolTip(swap);
    m_swap->setAccessibleName(swap);
}

void ReviewComparisonBar::cancelHold()
{
    m_keyDown = false;
    m_hold->setDown(false);
    m_pair.setPeeking(false);
}

void ReviewComparisonBar::hideEvent(QHideEvent* event)
{
    cancelHold();
    QWidget::hideEvent(event);
}

bool ReviewComparisonBar::eventFilter(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    // Popups grab the keyboard without necessarily deactivating the owning window.
    if ((watched == parentWidget() && (type == QEvent::WindowDeactivate || type == QEvent::Hide)) ||
        (type == QEvent::FocusOut && static_cast<QFocusEvent*>(event)->reason() == Qt::PopupFocusReason)) {
        cancelHold();
        return false;
    }
    if (type != QEvent::ShortcutOverride && type != QEvent::KeyPress && type != QEvent::KeyRelease)
        return false;
    if (!isVisible() || !m_pair.ready() || m_shortcut.isEmpty())
        return false;

    const auto& key = *static_cast<QKeyEvent*>(event);
    const auto combination = labelqt::ui::normalizedShortcutKeyCombination(key);
    if (type == QEvent::KeyRelease) {
        // Modifiers may have been released first.
        if (!m_keyDown || combination.key() != m_shortcut[0].key())
            return false;
        if (!key.isAutoRepeat()) {
            m_keyDown = false;
            m_pair.setPeeking(m_hold->isDown());
        }
    }
    else {
        const auto* focus = QApplication::focusWidget();
        if (combination != m_shortcut[0] || QApplication::activePopupWidget() ||
            qobject_cast<const QComboBox*>(focus) || (focus && focus->testAttribute(Qt::WA_InputMethodEnabled)))
            return false;
        if (type == QEvent::KeyPress && !key.isAutoRepeat()) {
            m_keyDown = true;
            m_pair.setPeeking(true);
        }
    }
    event->accept();
    return true;
}
