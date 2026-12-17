#include "core/AppPreferences.h"
#include "core/ShortcutSettings.h"

#include <QSet>
#include <algorithm>
#include <utility>

namespace labelqt::core {
using detail::shortcutSettings;
using detail::ShortcutUsage;

QVector<SpecialSymbol> defaultSpecialSymbols()
{
    return {
        {QStringLiteral("♡"), {}, QKeySequence(Qt::ALT | Qt::Key_H)},
        {QStringLiteral("♥"), {}, QKeySequence(Qt::ALT | Qt::Key_O)},
        {QStringLiteral("※"), {}, QKeySequence(Qt::ALT | Qt::Key_Slash)},
        {QStringLiteral("「"), {}, QKeySequence(Qt::ALT | Qt::Key_BracketLeft)},
        {QStringLiteral("」"), {}, QKeySequence(Qt::ALT | Qt::Key_BracketRight)},
        {QStringLiteral("『"), {}, QKeySequence(Qt::ALT | Qt::Key_Less)},
        {QStringLiteral("』"), {}, QKeySequence(Qt::ALT | Qt::Key_Greater)},
        {QStringLiteral("♪"), {}, QKeySequence(Qt::ALT | Qt::Key_M)},
        {QStringLiteral("☆"), {}, QKeySequence(Qt::ALT | Qt::Key_N)},
    };
}

bool SpecialSymbol::isValid() const
{
    const auto singleLine = [](const QString& value) {
        return value.isValidUtf16() && std::ranges::none_of(value, [](QChar c) {
                   return c.category() == QChar::Other_Control || c == QChar::LineSeparator ||
                          c == QChar::ParagraphSeparator;
               });
    };
    return text.size() <= 64 && name.size() <= 80 && !text.trimmed().isEmpty() && singleLine(text) && singleLine(name);
}

QVector<LabelGroupStyle> defaultLabelGroupStyles()
{
    return {
        {QColor(QStringLiteral("#ef4444")), 20.0, 10.0, MarkerShape::Circle},
        {QColor(QStringLiteral("#2563eb")), 20.0, 10.0, MarkerShape::Square},
        {QColor(QStringLiteral("#10b981")), 20.0, 10.0, MarkerShape::Circle},
    };
}

AppPreferences AppPreferences::fromValues(AppPreferencesValues values)
{
    values.backupMaximumCount = std::clamp(values.backupMaximumCount, 0, 10000);
    AppPreferences preferences;
    preferences.m_values = std::move(values);
    return preferences;
}

AppPreferencesValues AppPreferences::values() const
{
    return m_values;
}

QKeyCombination AppPreferences::normalizedShortcutKey(QKeyCombination key)
{
    // The main Return key and numeric keypad Enter invoke the same command.
    const auto modifiers = key.keyboardModifiers() & ~Qt::KeypadModifier;
    return QKeyCombination(modifiers, key.key() == Qt::Key_Enter ? Qt::Key_Return : key.key());
}

QStringList AppPreferences::conflictingImageReviewShortcuts() const
{
    // Keep earlier bindings, especially a user's existing hold key when upgrading.
    QList<QKeyCombination> used;
    QStringList conflicts;
    for (const auto& setting : shortcutSettings) {
        if (setting.usage != ShortcutUsage::ImageReview)
            continue;
        const auto& sequence = m_values.*setting.field;
        if (sequence.isEmpty())
            continue;
        const auto key = normalizedShortcutKey(sequence[0]);
        if (used.contains(key))
            conflicts.append(QString::fromLatin1(setting.key));
        else
            used.append(key);
    }
    return conflicts;
}

static QMap<QString, QKeySequence> mainBindings(const AppPreferencesValues& values)
{
    QMap<QString, QKeySequence> bindings;
    for (const auto& setting : shortcutSettings)
        if (setting.usage == ShortcutUsage::MainWindow)
            bindings.insert(QString::fromLatin1(setting.key), values.*setting.field);
    for (auto it = values.automationShortcuts.begin(); it != values.automationShortcuts.end(); ++it)
        bindings.insert(QStringLiteral("automation.") + it.key(), it.value());
    for (auto standard : {QKeySequence::New, QKeySequence::Open, QKeySequence::Save, QKeySequence::SaveAs,
                          QKeySequence::Copy, QKeySequence::Cut, QKeySequence::Paste})
        bindings.insert(QStringLiteral("standard.%1").arg(static_cast<int>(standard)), QKeySequence(standard));
    if (!values.nextLabelShortcut.isEmpty())
        bindings.insert(QStringLiteral("previousLabel"),
                        QKeySequence(QKeyCombination(values.nextLabelShortcut[0].keyboardModifiers() |
                                                         values.previousLabelModifiers,
                                                     values.nextLabelShortcut[0].key())));
    return bindings;
}

QKeyCombination AppPreferences::normalizedSymbolKey(QKeyCombination key)
{
    key = normalizedShortcutKey(key);
    // Qt may report the shifted character or its base key, depending on platform and layout.
    const auto modifiers = key.keyboardModifiers();
    if (modifiers == Qt::AltModifier || modifiers == (Qt::AltModifier | Qt::ShiftModifier)) {
        if (key.key() == Qt::Key_Less || key.key() == Qt::Key_Comma)
            return Qt::ALT | Qt::Key_Less;
        if (key.key() == Qt::Key_Greater || key.key() == Qt::Key_Period)
            return Qt::ALT | Qt::Key_Greater;
    }
    return key;
}

QList<int> AppPreferences::invalidSymbolShortcuts() const
{
    QSet<int> used;
    const auto reserve = [&used](const QKeySequence& sequence) {
        if (!sequence.isEmpty())
            used.insert(normalizedSymbolKey(sequence[0]).toCombined());
    };
    const auto bindings = mainBindings(m_values);
    for (const auto& sequence : bindings)
        reserve(sequence);
    reserve(m_values.imageReviewSaveIssueShortcut);
    reserve(m_values.imageReviewNextCategoryShortcut);
    // Alt+H is handled by the focused symbol editor; elsewhere it still opens Help.
    for (auto key : {Qt::Key_F, Qt::Key_E, Qt::Key_T})
        reserve(QKeySequence(Qt::ALT | key));
    for (auto standard : {QKeySequence::SelectAll, QKeySequence::Undo, QKeySequence::Redo, QKeySequence::Preferences,
                          QKeySequence::Quit})
        for (const auto& sequence : QKeySequence::keyBindings(standard))
            reserve(sequence);
    QList<int> invalid;
    for (int i = -1; i < m_values.specialSymbols.size(); ++i) {
        const auto& sequence = i < 0 ? m_values.symbolPickerShortcut : m_values.specialSymbols.at(i).shortcut;
        if (sequence.isEmpty())
            continue;
        const auto key = normalizedSymbolKey(sequence[0]);
        const bool functionKey = key.key() >= Qt::Key_F1 && key.key() <= Qt::Key_F35;
        if (sequence.count() != 1 || key.key() == Qt::Key_unknown || key.key() == Qt::Key_Escape ||
            key.key() == Qt::Key_Tab || key.key() == Qt::Key_Backtab ||
            (!functionKey && !(key.keyboardModifiers() & (Qt::ControlModifier | Qt::AltModifier | Qt::MetaModifier))) ||
            used.contains(key.toCombined()))
            invalid.append(i);
        else
            reserve(sequence);
    }
    return invalid;
}

QStringList AppPreferences::conflictingSearchShortcuts() const
{
    const auto bindings = mainBindings(m_values);
    QStringList conflicts;
    for (const auto& key : {QStringLiteral("findProjectShortcut"), QStringLiteral("nextSearchMatchShortcut"),
                            QStringLiteral("previousSearchMatchShortcut")}) {
        const auto sequence = bindings.value(key);
        if (sequence.isEmpty())
            continue;
        for (auto it = bindings.begin(); it != bindings.end(); ++it) {
            if (it.key() == key || it->isEmpty())
                continue;
            if (sequence.matches(*it) != QKeySequence::NoMatch || it->matches(sequence) != QKeySequence::NoMatch) {
                conflicts.append(key);
                break;
            }
        }
    }
    return conflicts;
}

double AppPreferences::labelMarkerDiameterPixels() const noexcept
{
    return m_values.labelMarkerDiameterPixels;
}

double AppPreferences::labelMarkerFontPointSize() const noexcept
{
    return m_values.labelMarkerFontPointSize;
}

bool AppPreferences::labelTablePreserveLineBreaks() const noexcept
{
    return m_values.labelTablePreserveLineBreaks;
}

int AppPreferences::labelTableMaxTextRows() const noexcept
{
    return m_values.labelTableMaxTextRows;
}

QString AppPreferences::labelTableFontFamily() const
{
    return m_values.labelTableFontFamily;
}

double AppPreferences::labelTableFontPointSize() const noexcept
{
    return m_values.labelTableFontPointSize;
}

QString AppPreferences::labelTextEditorFontFamily() const
{
    return m_values.labelTextEditorFontFamily;
}

double AppPreferences::labelTextEditorFontPointSize() const noexcept
{
    return m_values.labelTextEditorFontPointSize;
}

QString AppPreferences::markerTextBubbleFontFamily() const
{
    return m_values.markerTextBubbleFontFamily;
}

double AppPreferences::markerTextBubbleFontPointSize() const noexcept
{
    return m_values.markerTextBubbleFontPointSize;
}

double AppPreferences::markerTextBubbleOpacity() const noexcept
{
    return m_values.markerTextBubbleOpacity;
}

int AppPreferences::markerTextBubbleMaxLineCharacters() const noexcept
{
    return m_values.markerTextBubbleMaxLineCharacters;
}

double AppPreferences::canvasLabelTextEditorOpacity() const noexcept
{
    return m_values.canvasLabelTextEditorOpacity;
}

ColorScheme AppPreferences::colorScheme() const noexcept
{
    return m_values.colorScheme;
}

QString AppPreferences::applicationLanguage() const
{
    return m_values.applicationLanguage;
}

TextDiffCleanupMode AppPreferences::textDiffCleanupMode() const noexcept
{
    return m_values.textDiffCleanupMode;
}

bool AppPreferences::showAutomationRunLog() const noexcept
{
    return m_values.showAutomationRunLog;
}

QString AppPreferences::automationPythonCommand() const
{
    return m_values.automationPythonCommand;
}

QStringList AppPreferences::automationPythonArguments() const
{
    return m_values.automationPythonArguments;
}

bool AppPreferences::automationAutoInstallRequirements() const noexcept
{
    return m_values.automationAutoInstallRequirements;
}

QString AppPreferences::automationPipIndexUrl() const
{
    return m_values.automationPipIndexUrl;
}

const QMap<QString, QKeySequence>& AppPreferences::automationShortcuts() const noexcept
{
    return m_values.automationShortcuts;
}

Qt::KeyboardModifiers AppPreferences::moveLabelModifiers() const noexcept
{
    return m_values.moveLabelModifiers;
}

Qt::KeyboardModifiers AppPreferences::previousLabelModifiers() const noexcept
{
    return m_values.previousLabelModifiers;
}

QKeySequence AppPreferences::undoShortcut() const
{
    return m_values.undoShortcut;
}

QKeySequence AppPreferences::redoShortcut() const
{
    return m_values.redoShortcut;
}

QKeySequence AppPreferences::nextLabelShortcut() const
{
    return m_values.nextLabelShortcut;
}

QKeySequence AppPreferences::alternatePreviousLabelShortcut() const
{
    return m_values.alternatePreviousLabelShortcut;
}

QKeySequence AppPreferences::alternateNextLabelShortcut() const
{
    return m_values.alternateNextLabelShortcut;
}

QKeySequence AppPreferences::previousPageShortcut() const
{
    return m_values.previousPageShortcut;
}

QKeySequence AppPreferences::nextPageShortcut() const
{
    return m_values.nextPageShortcut;
}

QKeySequence AppPreferences::editLabelTextShortcut() const
{
    return m_values.editLabelTextShortcut;
}

QKeySequence AppPreferences::commitLabelTextShortcut() const
{
    return m_values.commitLabelTextShortcut;
}

QKeySequence AppPreferences::deleteLabelShortcut() const
{
    return m_values.deleteLabelShortcut;
}

QKeySequence AppPreferences::findProjectShortcut() const
{
    return m_values.findProjectShortcut;
}

QKeySequence AppPreferences::nextSearchMatchShortcut() const
{
    return m_values.nextSearchMatchShortcut;
}

QKeySequence AppPreferences::previousSearchMatchShortcut() const
{
    return m_values.previousSearchMatchShortcut;
}

QKeySequence AppPreferences::imageReviewMarkShortcut() const
{
    return m_values.imageReviewMarkShortcut;
}

QKeySequence AppPreferences::imageReviewPreviousPageShortcut() const
{
    return m_values.imageReviewPreviousPageShortcut;
}

QKeySequence AppPreferences::imageReviewNextPageShortcut() const
{
    return m_values.imageReviewNextPageShortcut;
}

QKeySequence AppPreferences::imageReviewSaveIssueShortcut() const
{
    return m_values.imageReviewSaveIssueShortcut;
}

QKeySequence AppPreferences::imageReviewNextCategoryShortcut() const
{
    return m_values.imageReviewNextCategoryShortcut;
}

QKeySequence AppPreferences::imageReviewHoldShortcut() const
{
    return m_values.imageReviewHoldShortcut;
}

QString AppPreferences::backupPath() const
{
    return m_values.backupPath;
}

int AppPreferences::backupIntervalSeconds() const noexcept
{
    return m_values.backupIntervalSeconds;
}
int AppPreferences::backupMaximumCount() const noexcept
{
    return m_values.backupMaximumCount;
}

const QVector<LabelGroupStyle>& AppPreferences::groupStyles() const noexcept
{
    return m_values.groupStyles;
}

} // namespace labelqt::core
