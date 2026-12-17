#include "core/AppPreferences.h"

#include "core/RuntimePaths.h"

#include <QByteArray>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <QJsonValue>
#include <QKeySequence>
#include <QSet>
#include <QStringList>

#include <algorithm>
#include <cmath>
#include <optional>
#include <utility>

namespace labelqt::core {

namespace {
QColor colorFromJsonValue(const QJsonValue& value)
{
    if (value.isString()) {
        const QColor color(value.toString());
        return color.isValid() ? color : QColor();
    }

    if (value.isDouble()) {
        const auto rgb = static_cast<QRgb>(value.toInt());
        return QColor::fromRgb(rgb);
    }

    return {};
}

AppPreferenceWarning makeWarning(AppPreferenceWarningType type, QString key = {}, QString detail = {},
                                 qsizetype index = -1)
{
    return AppPreferenceWarning{type, std::move(key), std::move(detail), index};
}

double positiveNumberFromJsonValue(const QJsonObject& object, const QString& key, double fallback, double minimum,
                                   double maximum, AppPreferenceWarningType wrongType,
                                   AppPreferenceWarningType outOfRange, const QString& displayPrefix,
                                   QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined()) {
        return fallback;
    }

    if (!value.isDouble()) {
        warnings.append(makeWarning(wrongType, QStringLiteral("%1.%2").arg(displayPrefix, key)));
        return fallback;
    }

    const double size = value.toDouble();
    if (size < minimum || size > maximum) {
        warnings.append(makeWarning(outOfRange, QStringLiteral("%1.%2").arg(displayPrefix, key)));
        return fallback;
    }

    return size;
}

int positiveIntegerFromJsonValue(const QJsonObject& object, const QString& key, const QString& displayKey, int fallback,
                                 int minimum, int maximum, AppPreferenceWarningType wrongType,
                                 AppPreferenceWarningType outOfRange, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined()) {
        return fallback;
    }

    if (!value.isDouble()) {
        warnings.append(makeWarning(wrongType, displayKey));
        return fallback;
    }

    const double number = value.toDouble();
    if (number < minimum || number > maximum || std::floor(number) != number) {
        warnings.append(makeWarning(outOfRange, displayKey));
        return fallback;
    }

    return static_cast<int>(number);
}

double nonNegativeNumberFromJsonValue(const QJsonObject& object, const QString& key, const QString& displayKey,
                                      double fallback, double maximum, AppPreferenceWarningType wrongType,
                                      AppPreferenceWarningType outOfRange, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined()) {
        return fallback;
    }

    if (!value.isDouble()) {
        warnings.append(makeWarning(wrongType, displayKey));
        return fallback;
    }

    const double number = value.toDouble();
    if (number < 0.0 || number > maximum) {
        warnings.append(makeWarning(outOfRange, displayKey));
        return fallback;
    }

    return number;
}

double boundedNumberFromJsonValue(const QJsonObject& object, const QString& key, const QString& displayKey,
                                  double fallback, double minimum, double maximum, AppPreferenceWarningType wrongType,
                                  AppPreferenceWarningType outOfRange, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue value = object.value(key);
    if (value.isUndefined()) {
        return fallback;
    }

    if (!value.isDouble()) {
        warnings.append(makeWarning(wrongType, displayKey));
        return fallback;
    }

    const double number = value.toDouble();
    if (number < minimum || number > maximum) {
        warnings.append(makeWarning(outOfRange, displayKey));
        return fallback;
    }

    return number;
}

constexpr struct {
    MarkerShape shape;
    QLatin1StringView key;
} markerShapes[] = {
    {MarkerShape::Circle, QLatin1StringView("circle")},
    {MarkerShape::Square, QLatin1StringView("square")},
    {MarkerShape::Diamond, QLatin1StringView("diamond")},
    {MarkerShape::Hexagon, QLatin1StringView("hexagon")},
    {MarkerShape::Shield, QLatin1StringView("shield")},
};

MarkerShape markerShapeFromString(const QString& markerStyle, MarkerShape fallback, qsizetype index,
                                  QVector<AppPreferenceWarning>& warnings)
{
    for (const auto& entry : markerShapes)
        if (markerStyle == entry.key)
            return entry.shape;

    warnings.append(makeWarning(AppPreferenceWarningType::GroupStyleMarkerStyleInvalid, {}, {}, index));
    return fallback;
}

Qt::KeyboardModifiers modifiersFromString(const QString& text, const QString& key, Qt::KeyboardModifiers fallback,
                                          AppPreferenceWarningType warningType, QVector<AppPreferenceWarning>& warnings)
{
    Qt::KeyboardModifiers modifiers;
    const QStringList parts = text.toLower().split(QLatin1Char('+'), Qt::SkipEmptyParts);
    if (parts.isEmpty()) {
        warnings.append(makeWarning(warningType, key));
        return fallback;
    }

    for (const QString& rawPart : parts) {
        const QString part = rawPart.trimmed();
        if (part == QStringLiteral("none")) {
            if (parts.size() == 1) {
                return Qt::NoModifier;
            }
            warnings.append(makeWarning(warningType, key));
            return fallback;
        }
        if (part == QStringLiteral("ctrl") || part == QStringLiteral("control")) {
            modifiers |= Qt::ControlModifier;
        }
        else if (part == QStringLiteral("shift")) {
            modifiers |= Qt::ShiftModifier;
        }
        else if (part == QStringLiteral("alt")) {
            modifiers |= Qt::AltModifier;
        }
        else if (part == QStringLiteral("meta") || part == QStringLiteral("super") || part == QStringLiteral("cmd")) {
            modifiers |= Qt::MetaModifier;
        }
        else {
            warnings.append(makeWarning(warningType, key));
            return fallback;
        }
    }

    return modifiers;
}

enum class ShortcutUsage { MainWindow, ImageReview, SymbolPicker };

struct ShortcutSetting {
    const char* key;
    QKeySequence AppPreferencesValues::* field;
    AppPreferenceWarningType invalid;
    ShortcutUsage usage{ShortcutUsage::MainWindow};
};

constexpr ShortcutSetting shortcutSettings[] = {
    {"symbolPickerShortcut", &AppPreferencesValues::symbolPickerShortcut,
     AppPreferenceWarningType::SymbolShortcutInvalid, ShortcutUsage::SymbolPicker},
    {"undoShortcut", &AppPreferencesValues::undoShortcut, AppPreferenceWarningType::UndoShortcutInvalid},
    {"redoShortcut", &AppPreferencesValues::redoShortcut, AppPreferenceWarningType::RedoShortcutInvalid},
    {"nextLabelShortcut", &AppPreferencesValues::nextLabelShortcut, AppPreferenceWarningType::NextLabelShortcutInvalid},
    {"alternatePreviousLabelShortcut", &AppPreferencesValues::alternatePreviousLabelShortcut,
     AppPreferenceWarningType::AlternatePreviousLabelShortcutInvalid},
    {"alternateNextLabelShortcut", &AppPreferencesValues::alternateNextLabelShortcut,
     AppPreferenceWarningType::AlternateNextLabelShortcutInvalid},
    {"previousPageShortcut", &AppPreferencesValues::previousPageShortcut,
     AppPreferenceWarningType::PreviousPageShortcutInvalid},
    {"nextPageShortcut", &AppPreferencesValues::nextPageShortcut, AppPreferenceWarningType::NextPageShortcutInvalid},
    {"editLabelTextShortcut", &AppPreferencesValues::editLabelTextShortcut,
     AppPreferenceWarningType::EditLabelTextShortcutInvalid},
    {"commitLabelTextShortcut", &AppPreferencesValues::commitLabelTextShortcut,
     AppPreferenceWarningType::CommitLabelTextShortcutInvalid},
    {"deleteLabelShortcut", &AppPreferencesValues::deleteLabelShortcut,
     AppPreferenceWarningType::DeleteLabelShortcutInvalid},
    {"findProjectShortcut", &AppPreferencesValues::findProjectShortcut,
     AppPreferenceWarningType::FindProjectShortcutInvalid},
    {"nextSearchMatchShortcut", &AppPreferencesValues::nextSearchMatchShortcut,
     AppPreferenceWarningType::NextSearchMatchShortcutInvalid},
    {"previousSearchMatchShortcut", &AppPreferencesValues::previousSearchMatchShortcut,
     AppPreferenceWarningType::PreviousSearchMatchShortcutInvalid},
    {"imageReviewHoldShortcut", &AppPreferencesValues::imageReviewHoldShortcut,
     AppPreferenceWarningType::ImageReviewHoldShortcutInvalid, ShortcutUsage::ImageReview},
    {"imageReviewMarkShortcut", &AppPreferencesValues::imageReviewMarkShortcut,
     AppPreferenceWarningType::ImageReviewMarkShortcutInvalid, ShortcutUsage::ImageReview},
    {"imageReviewNextPageShortcut", &AppPreferencesValues::imageReviewNextPageShortcut,
     AppPreferenceWarningType::ImageReviewNextPageShortcutInvalid, ShortcutUsage::ImageReview},
    {"imageReviewPreviousPageShortcut", &AppPreferencesValues::imageReviewPreviousPageShortcut,
     AppPreferenceWarningType::ImageReviewPreviousPageShortcutInvalid, ShortcutUsage::ImageReview},
    {"imageReviewSaveIssueShortcut", &AppPreferencesValues::imageReviewSaveIssueShortcut,
     AppPreferenceWarningType::ImageReviewSaveIssueShortcutInvalid, ShortcutUsage::ImageReview},
    {"imageReviewNextCategoryShortcut", &AppPreferencesValues::imageReviewNextCategoryShortcut,
     AppPreferenceWarningType::ImageReviewNextCategoryShortcutInvalid, ShortcutUsage::ImageReview},
};

void readShortcuts(const QJsonObject& input, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    for (const auto& setting : shortcutSettings) {
        const auto key = QString::fromLatin1(setting.key);
        const auto value = input.value(key);
        if (value.isUndefined())
            continue;

        const auto text = value.toString().trimmed();
        const auto sequence = QKeySequence::fromString(text, QKeySequence::PortableText);
        const bool single = setting.usage != ShortcutUsage::MainWindow;
        if (single && value.isString() && text.isEmpty()) {
            values.*setting.field = QKeySequence{};
            continue;
        }
        if (sequence.isEmpty() || sequence.toString(QKeySequence::PortableText).isEmpty() ||
            (single && sequence.count() != 1)) {
            if (setting.usage == ShortcutUsage::SymbolPicker)
                values.*setting.field = {};
            warnings.append(makeWarning(setting.invalid, QStringLiteral("input.") + key));
            continue;
        }
        values.*setting.field = sequence;
    }
}

QString modifiersToString(Qt::KeyboardModifiers modifiers)
{
    if (modifiers == Qt::NoModifier) {
        return QStringLiteral("none");
    }

    QStringList parts;
    if (modifiers.testFlag(Qt::ControlModifier)) {
        parts.append(QStringLiteral("ctrl"));
    }
    if (modifiers.testFlag(Qt::ShiftModifier)) {
        parts.append(QStringLiteral("shift"));
    }
    if (modifiers.testFlag(Qt::AltModifier)) {
        parts.append(QStringLiteral("alt"));
    }
    if (modifiers.testFlag(Qt::MetaModifier)) {
        parts.append(QStringLiteral("meta"));
    }
    return parts.join(QLatin1Char('+'));
}

// Keep the existing appearance.style values readable by earlier releases.
ColorScheme readColorScheme(const QJsonObject& appearance, QVector<AppPreferenceWarning>& warnings)
{
    const auto value = appearance.value(QStringLiteral("style"));
    if (!value.isUndefined() && !value.isString())
        warnings.append(makeWarning(AppPreferenceWarningType::AppearanceStyleWrongType, QStringLiteral("appearance.style")));

    const auto style = value.toString().trimmed();
    if (style == QStringLiteral("Qlementine"))
        return ColorScheme::FollowSystem;
    if (style == QStringLiteral("Qlementine Light"))
        return ColorScheme::Light;
    if (style == QStringLiteral("Qlementine Dark"))
        return ColorScheme::Dark;

    // Legacy configurations stored a stylesheet separately from the Qt style plugin.
    const auto theme = appearance.value(QStringLiteral("theme")).toString().trimmed();
    if (theme == QStringLiteral("breezeLight"))
        return ColorScheme::Light;
    if (theme == QStringLiteral("breezeDark"))
        return ColorScheme::Dark;
    return ColorScheme::FollowSystem;
}

QString colorSchemeName(ColorScheme scheme)
{
    switch (scheme) {
    case ColorScheme::FollowSystem:
        return QStringLiteral("Qlementine");
    case ColorScheme::Light:
        return QStringLiteral("Qlementine Light");
    case ColorScheme::Dark:
        return QStringLiteral("Qlementine Dark");
    }
    return {};
}

QString markerShapeToString(MarkerShape markerShape)
{
    for (const auto& entry : markerShapes)
        if (entry.shape == markerShape)
            return entry.key.toString();
    return QStringLiteral("circle");
}

TextDiffCleanupMode textDiffCleanupModeFromString(const QString& text, TextDiffCleanupMode fallback, const QString& key,
                                                  QVector<AppPreferenceWarning>& warnings)
{
    const QString normalized = text.trimmed().toLower();
    if (normalized == QStringLiteral("auto")) {
        return TextDiffCleanupMode::Auto;
    }
    if (normalized == QStringLiteral("semantic")) {
        return TextDiffCleanupMode::Semantic;
    }
    if (normalized == QStringLiteral("raw")) {
        return TextDiffCleanupMode::Raw;
    }

    warnings.append(makeWarning(AppPreferenceWarningType::TextDiffCleanupModeInvalid, key));
    return fallback;
}

QString textDiffCleanupModeToString(TextDiffCleanupMode mode)
{
    switch (mode) {
    case TextDiffCleanupMode::Semantic:
        return QStringLiteral("semantic");
    case TextDiffCleanupMode::Raw:
        return QStringLiteral("raw");
    case TextDiffCleanupMode::Auto:
        break;
    }
    return QStringLiteral("auto");
}

std::optional<QVector<LabelGroupStyle>> groupStylesFromJsonValue(const QJsonValue& value, double defaultMarkerDiameter,
                                                                 double defaultFontPointSize,
                                                                 QVector<AppPreferenceWarning>& warnings)
{
    QVector<LabelGroupStyle> styles;
    if (value.isUndefined()) {
        return std::nullopt;
    }

    if (!value.isArray()) {
        warnings.append(makeWarning(AppPreferenceWarningType::GroupStylesNotArray));
        return std::nullopt;
    }

    const QJsonArray groupStyles = value.toArray();
    styles.reserve(groupStyles.size());
    for (qsizetype i = 0; i < groupStyles.size(); ++i) {
        if (!groupStyles.at(i).isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::GroupStyleNotObject, {}, {}, i));
            styles.append(LabelGroupStyle{});
            continue;
        }

        const QJsonObject groupStyleObject = groupStyles.at(i).toObject();
        LabelGroupStyle groupStyle;
        groupStyle.markerDiameter = defaultMarkerDiameter;
        groupStyle.fontPointSize = defaultFontPointSize;

        const QJsonValue colorValue = groupStyleObject.value(QStringLiteral("groupColor"));
        if (!colorValue.isUndefined()) {
            const QColor color = colorFromJsonValue(colorValue);
            if (color.isValid()) {
                groupStyle.groupColor = color;
            }
            else {
                warnings.append(makeWarning(AppPreferenceWarningType::InvalidGroupStyleColor, {}, {}, i));
            }
        }

        groupStyle.markerDiameter =
            positiveNumberFromJsonValue(groupStyleObject, QStringLiteral("markerDiameter"), groupStyle.markerDiameter,
                                        1.0, 256.0, AppPreferenceWarningType::GroupStyleMarkerSizeWrongType,
                                        AppPreferenceWarningType::GroupStyleMarkerSizeOutOfRange,
                                        QStringLiteral("groupStyles[%1]").arg(i), warnings);
        groupStyle.fontPointSize =
            positiveNumberFromJsonValue(groupStyleObject, QStringLiteral("fontPointSize"), groupStyle.fontPointSize,
                                        0.1, 256.0, AppPreferenceWarningType::GroupStyleMarkerSizeWrongType,
                                        AppPreferenceWarningType::GroupStyleMarkerSizeOutOfRange,
                                        QStringLiteral("groupStyles[%1]").arg(i), warnings);

        const QJsonValue markerStyleValue = groupStyleObject.value(QStringLiteral("markerStyle"));
        if (!markerStyleValue.isUndefined()) {
            if (markerStyleValue.isString()) {
                groupStyle.markerShape =
                    markerShapeFromString(markerStyleValue.toString(), groupStyle.markerShape, i, warnings);
            }
            else {
                warnings.append(makeWarning(AppPreferenceWarningType::GroupStyleMarkerStyleInvalid, {}, {}, i));
            }
        }

        styles.append(groupStyle);
    }
    return styles;
}

void readSymbols(const QJsonValue& value, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    if (value.isUndefined())
        return;
    const auto key = QStringLiteral("specialSymbols");
    if (!value.isArray() || value.toArray().size() > maxSpecialSymbols) {
        warnings.append(makeWarning(AppPreferenceWarningType::SpecialSymbolInvalid, key));
        return;
    }
    values.specialSymbols.clear();
    const auto array = value.toArray();
    for (int i = 0; i < array.size(); ++i) {
        const auto item = array.at(i).toObject();
        const auto name = item.value("name");
        const auto shortcut = item.value("shortcut");
        SpecialSymbol entry{item.value("text").toString(), name.toString(),
                            QKeySequence::fromString(shortcut.toString().trimmed(), QKeySequence::PortableText)};
        const auto path = QStringLiteral("specialSymbols[%1]").arg(i);
        if (!entry.isValid() || (!name.isUndefined() && !name.isString())) {
            warnings.append(makeWarning(AppPreferenceWarningType::SpecialSymbolInvalid, path));
            continue;
        }
        if ((!shortcut.isUndefined() && !shortcut.isString()) ||
            (!shortcut.toString().trimmed().isEmpty() && entry.shortcut.isEmpty())) {
            warnings.append(makeWarning(AppPreferenceWarningType::SymbolShortcutInvalid, path));
        }
        values.specialSymbols.append(entry);
    }
}

QJsonArray groupStylesToJsonArray(const QVector<LabelGroupStyle>& groupStyles)
{
    QJsonArray array;
    for (const LabelGroupStyle& groupStyle : groupStyles) {
        QJsonObject style;
        style.insert(QStringLiteral("groupColor"),
                     groupStyle.groupColor.isValid() ? groupStyle.groupColor.name() : QString());
        style.insert(QStringLiteral("markerDiameter"), groupStyle.markerDiameter);
        style.insert(QStringLiteral("fontPointSize"), groupStyle.fontPointSize);
        style.insert(QStringLiteral("markerStyle"), markerShapeToString(groupStyle.markerShape));
        array.append(style);
    }
    return array;
}
} // namespace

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

AppPreferencesLoadResult AppPreferences::loadFromDocument(const QJsonDocument& document,
                                                          const QJsonParseError* parseError)
{
    AppPreferences preferences;
    QVector<AppPreferenceWarning> warnings;

    if (parseError != nullptr && parseError->error != QJsonParseError::NoError) {
        warnings.append(makeWarning(AppPreferenceWarningType::InvalidJson, {}, parseError->errorString()));
        return {preferences, warnings};
    }

    if (!document.isObject()) {
        warnings.append(makeWarning(AppPreferenceWarningType::RootNotObject));
        return {preferences, warnings};
    }

    const QJsonObject root = document.object();
    const QJsonValue automationValue = root.value(QStringLiteral("automation"));
    if (!automationValue.isUndefined()) {
        if (!automationValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::AutomationNotObject));
        }
        else {
            const QJsonValue showRunLogValue = automationValue.toObject().value(QStringLiteral("showRunLog"));
            if (!showRunLogValue.isUndefined()) {
                if (showRunLogValue.isBool()) {
                    preferences.m_values.showAutomationRunLog = showRunLogValue.toBool();
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::AutomationShowRunLogWrongType,
                                                QStringLiteral("automation.showRunLog")));
                }
            }

            const QJsonValue pythonValue = automationValue.toObject().value(QStringLiteral("python"));
            if (!pythonValue.isUndefined()) {
                if (!pythonValue.isObject()) {
                    warnings.append(makeWarning(AppPreferenceWarningType::AutomationPythonNotObject,
                                                QStringLiteral("automation.python")));
                }
                else {
                    const QJsonObject python = pythonValue.toObject();
                    const QJsonValue commandValue = python.value(QStringLiteral("command"));
                    if (!commandValue.isUndefined()) {
                        if (commandValue.isString()) {
                            preferences.m_values.automationPythonCommand = commandValue.toString().trimmed();
                        }
                        else {
                            warnings.append(makeWarning(AppPreferenceWarningType::AutomationPythonCommandWrongType,
                                                        QStringLiteral("automation.python.command")));
                        }
                    }

                    const QJsonValue argumentsValue = python.value(QStringLiteral("arguments"));
                    if (!argumentsValue.isUndefined()) {
                        if (!argumentsValue.isArray()) {
                            warnings.append(makeWarning(AppPreferenceWarningType::AutomationPythonArgumentsNotArray,
                                                        QStringLiteral("automation.python.arguments")));
                        }
                        else {
                            const QJsonArray arguments = argumentsValue.toArray();
                            for (qsizetype i = 0; i < arguments.size(); ++i) {
                                if (!arguments.at(i).isString()) {
                                    warnings.append(
                                        makeWarning(AppPreferenceWarningType::AutomationPythonArgumentWrongType,
                                                    QStringLiteral("automation.python.arguments"), {}, i));
                                    continue;
                                }
                                preferences.m_values.automationPythonArguments.append(arguments.at(i).toString());
                            }
                        }
                    }

                    const QJsonValue autoInstallValue = python.value(QStringLiteral("autoInstallRequirements"));
                    if (!autoInstallValue.isUndefined()) {
                        if (autoInstallValue.isBool()) {
                            preferences.m_values.automationAutoInstallRequirements = autoInstallValue.toBool();
                        }
                        else {
                            warnings.append(
                                makeWarning(AppPreferenceWarningType::AutomationPythonAutoInstallRequirementsWrongType,
                                            QStringLiteral("automation.python.autoInstallRequirements")));
                        }
                    }

                    const QJsonValue pipIndexValue = python.value(QStringLiteral("pipIndexUrl"));
                    if (!pipIndexValue.isUndefined()) {
                        if (pipIndexValue.isString()) {
                            preferences.m_values.automationPipIndexUrl = pipIndexValue.toString().trimmed();
                        }
                        else {
                            warnings.append(makeWarning(AppPreferenceWarningType::AutomationPythonPipIndexUrlWrongType,
                                                        QStringLiteral("automation.python.pipIndexUrl")));
                        }
                    }
                }
            }

            const QJsonValue shortcutsValue = automationValue.toObject().value(QStringLiteral("shortcuts"));
            if (!shortcutsValue.isUndefined()) {
                if (!shortcutsValue.isObject()) {
                    warnings.append(makeWarning(AppPreferenceWarningType::AutomationShortcutsNotObject,
                                                QStringLiteral("automation.shortcuts")));
                }
                else {
                    const QJsonObject shortcuts = shortcutsValue.toObject();
                    for (auto it = shortcuts.constBegin(); it != shortcuts.constEnd(); ++it) {
                        const QString scriptId = it.key().trimmed();
                        if (scriptId.isEmpty()) {
                            warnings.append(makeWarning(AppPreferenceWarningType::AutomationShortcutInvalid,
                                                        QStringLiteral("automation.shortcuts")));
                            continue;
                        }
                        if (!it.value().isString()) {
                            warnings.append(makeWarning(AppPreferenceWarningType::AutomationShortcutInvalid,
                                                        QStringLiteral("automation.shortcuts.%1").arg(scriptId)));
                            continue;
                        }

                        const QString shortcutText = it.value().toString().trimmed();
                        const QKeySequence shortcut =
                            QKeySequence::fromString(shortcutText, QKeySequence::PortableText);
                        if (shortcut.isEmpty()) {
                            warnings.append(makeWarning(AppPreferenceWarningType::AutomationShortcutInvalid,
                                                        QStringLiteral("automation.shortcuts.%1").arg(scriptId)));
                            continue;
                        }
                        preferences.m_values.automationShortcuts.insert(scriptId, shortcut);
                    }
                }
            }
        }
    }

    const QJsonValue appearanceValue = root.value(QStringLiteral("appearance"));
    if (!appearanceValue.isUndefined()) {
        if (!appearanceValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::AppearanceNotObject));
        }
        else {
            preferences.m_values.colorScheme = readColorScheme(appearanceValue.toObject(), warnings);
            const QJsonValue languageValue = appearanceValue.toObject().value(QStringLiteral("language"));
            if (!languageValue.isUndefined()) {
                if (languageValue.isString()) {
                    preferences.m_values.applicationLanguage = languageValue.toString().trimmed();
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::AppearanceLanguageWrongType,
                                                QStringLiteral("appearance.language")));
                }
            }
        }
    }

    const QJsonValue proofreadingValue = root.value(QStringLiteral("proofreading"));
    if (!proofreadingValue.isUndefined()) {
        if (!proofreadingValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::ProofreadingNotObject));
        }
        else {
            const QJsonValue textDiffCleanupValue =
                proofreadingValue.toObject().value(QStringLiteral("textDiffCleanup"));
            if (!textDiffCleanupValue.isUndefined()) {
                if (textDiffCleanupValue.isString()) {
                    preferences.m_values.textDiffCleanupMode = textDiffCleanupModeFromString(
                        textDiffCleanupValue.toString(), preferences.m_values.textDiffCleanupMode,
                        QStringLiteral("proofreading.textDiffCleanup"), warnings);
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::TextDiffCleanupModeInvalid,
                                                QStringLiteral("proofreading.textDiffCleanup")));
                }
            }
        }
    }

    const QJsonValue labelMarkerValue = root.value(QStringLiteral("labelMarker"));
    if (!labelMarkerValue.isUndefined()) {
        if (!labelMarkerValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::LabelMarkerNotObject));
        }
        else {
            const QJsonObject labelMarker = labelMarkerValue.toObject();
            preferences.m_values.labelMarkerDiameterPixels = positiveNumberFromJsonValue(
                labelMarker, QStringLiteral("diameter"), preferences.m_values.labelMarkerDiameterPixels, 1.0, 256.0,
                AppPreferenceWarningType::MarkerSizeWrongType, AppPreferenceWarningType::MarkerSizeOutOfRange,
                QStringLiteral("labelMarker"), warnings);
            preferences.m_values.labelMarkerFontPointSize = positiveNumberFromJsonValue(
                labelMarker, QStringLiteral("fontPointSize"), preferences.m_values.labelMarkerFontPointSize, 0.1, 256.0,
                AppPreferenceWarningType::MarkerSizeWrongType, AppPreferenceWarningType::MarkerSizeOutOfRange,
                QStringLiteral("labelMarker"), warnings);
        }
    }

    const QJsonValue labelTableValue = root.value(QStringLiteral("labelTable"));
    if (!labelTableValue.isUndefined()) {
        if (!labelTableValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::LabelTableNotObject));
        }
        else {
            const QJsonObject labelTable = labelTableValue.toObject();
            const auto preserve = labelTable.value(QStringLiteral("preserveLineBreaks"));
            if (preserve.isBool())
                preferences.m_values.labelTablePreserveLineBreaks = preserve.toBool();
            else if (!preserve.isUndefined())
                warnings.append(makeWarning(AppPreferenceWarningType::LabelTableLineBreaksWrongType));
            preferences.m_values.labelTableMaxTextRows = positiveIntegerFromJsonValue(
                labelTable, QStringLiteral("maxTextRows"), QStringLiteral("labelTable.maxTextRows"),
                preferences.m_values.labelTableMaxTextRows, 1, 50,
                AppPreferenceWarningType::LabelTableMaxTextRowsWrongType,
                AppPreferenceWarningType::LabelTableMaxTextRowsOutOfRange, warnings);

            const QJsonValue fontFamilyValue = labelTable.value(QStringLiteral("fontFamily"));
            if (!fontFamilyValue.isUndefined()) {
                if (fontFamilyValue.isString()) {
                    preferences.m_values.labelTableFontFamily = fontFamilyValue.toString().trimmed();
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::LabelTableFontFamilyWrongType,
                                                QStringLiteral("labelTable.fontFamily")));
                }
            }

            preferences.m_values.labelTableFontPointSize = nonNegativeNumberFromJsonValue(
                labelTable, QStringLiteral("fontPointSize"), QStringLiteral("labelTable.fontPointSize"),
                preferences.m_values.labelTableFontPointSize, 256.0,
                AppPreferenceWarningType::LabelTableFontPointSizeWrongType,
                AppPreferenceWarningType::LabelTableFontPointSizeOutOfRange, warnings);
        }
    }

    const QJsonValue labelTextEditorValue = root.value(QStringLiteral("labelTextEditor"));
    if (!labelTextEditorValue.isUndefined()) {
        if (!labelTextEditorValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::LabelTextEditorNotObject));
        }
        else {
            const QJsonObject labelTextEditor = labelTextEditorValue.toObject();
            const QJsonValue fontFamilyValue = labelTextEditor.value(QStringLiteral("fontFamily"));
            if (!fontFamilyValue.isUndefined()) {
                if (fontFamilyValue.isString()) {
                    preferences.m_values.labelTextEditorFontFamily = fontFamilyValue.toString().trimmed();
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::LabelTextEditorFontFamilyWrongType,
                                                QStringLiteral("labelTextEditor.fontFamily")));
                }
            }

            preferences.m_values.labelTextEditorFontPointSize = nonNegativeNumberFromJsonValue(
                labelTextEditor, QStringLiteral("fontPointSize"), QStringLiteral("labelTextEditor.fontPointSize"),
                preferences.m_values.labelTextEditorFontPointSize, 256.0,
                AppPreferenceWarningType::LabelTextEditorFontPointSizeWrongType,
                AppPreferenceWarningType::LabelTextEditorFontPointSizeOutOfRange, warnings);
        }
    }

    const QJsonValue markerTextBubbleValue = root.value(QStringLiteral("markerTextBubble"));
    if (!markerTextBubbleValue.isUndefined()) {
        if (!markerTextBubbleValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::MarkerTextBubbleNotObject));
        }
        else {
            const QJsonObject markerTextBubble = markerTextBubbleValue.toObject();
            const QJsonValue fontFamilyValue = markerTextBubble.value(QStringLiteral("fontFamily"));
            if (!fontFamilyValue.isUndefined()) {
                if (fontFamilyValue.isString()) {
                    preferences.m_values.markerTextBubbleFontFamily = fontFamilyValue.toString().trimmed();
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::MarkerTextBubbleFontFamilyWrongType,
                                                QStringLiteral("markerTextBubble.fontFamily")));
                }
            }

            preferences.m_values.markerTextBubbleFontPointSize = nonNegativeNumberFromJsonValue(
                markerTextBubble, QStringLiteral("fontPointSize"), QStringLiteral("markerTextBubble.fontPointSize"),
                preferences.m_values.markerTextBubbleFontPointSize, 256.0,
                AppPreferenceWarningType::MarkerTextBubbleFontPointSizeWrongType,
                AppPreferenceWarningType::MarkerTextBubbleFontPointSizeOutOfRange, warnings);
            preferences.m_values.markerTextBubbleOpacity = boundedNumberFromJsonValue(
                markerTextBubble, QStringLiteral("opacity"), QStringLiteral("markerTextBubble.opacity"),
                preferences.m_values.markerTextBubbleOpacity, 0.0, 1.0,
                AppPreferenceWarningType::MarkerTextBubbleOpacityWrongType,
                AppPreferenceWarningType::MarkerTextBubbleOpacityOutOfRange, warnings);
            preferences.m_values.markerTextBubbleMaxLineCharacters = positiveIntegerFromJsonValue(
                markerTextBubble, QStringLiteral("maxLineCharacters"),
                QStringLiteral("markerTextBubble.maxLineCharacters"),
                preferences.m_values.markerTextBubbleMaxLineCharacters, 1, 200,
                AppPreferenceWarningType::MarkerTextBubbleMaxLineCharactersWrongType,
                AppPreferenceWarningType::MarkerTextBubbleMaxLineCharactersOutOfRange, warnings);
        }
    }

    const QJsonValue canvasLabelTextEditorValue = root.value(QStringLiteral("canvasLabelTextEditor"));
    if (!canvasLabelTextEditorValue.isUndefined()) {
        if (!canvasLabelTextEditorValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::CanvasLabelTextEditorNotObject));
        }
        else {
            const QJsonObject canvasLabelTextEditor = canvasLabelTextEditorValue.toObject();
            preferences.m_values.canvasLabelTextEditorOpacity = boundedNumberFromJsonValue(
                canvasLabelTextEditor, QStringLiteral("opacity"), QStringLiteral("canvasLabelTextEditor.opacity"),
                preferences.m_values.canvasLabelTextEditorOpacity, 0.0, 1.0,
                AppPreferenceWarningType::CanvasLabelTextEditorOpacityWrongType,
                AppPreferenceWarningType::CanvasLabelTextEditorOpacityOutOfRange, warnings);
        }
    }

    readSymbols(root.value("specialSymbols"), preferences.m_values, warnings);
    const QJsonValue inputValue = root.value(QStringLiteral("input"));
    if (!inputValue.isUndefined()) {
        if (!inputValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::InputNotObject));
        }
        else {
            const QJsonValue moveLabelModifierValue = inputValue.toObject().value(QStringLiteral("moveLabelModifier"));
            if (!moveLabelModifierValue.isUndefined()) {
                if (moveLabelModifierValue.isString()) {
                    preferences.m_values.moveLabelModifiers = modifiersFromString(
                        moveLabelModifierValue.toString(), QStringLiteral("input.moveLabelModifier"),
                        preferences.m_values.moveLabelModifiers, AppPreferenceWarningType::MoveLabelModifierInvalid,
                        warnings);
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::MoveLabelModifierInvalid,
                                                QStringLiteral("input.moveLabelModifier")));
                }
            }

            const QJsonObject input = inputValue.toObject();
            const QJsonValue previousLabelModifierValue = input.value(QStringLiteral("previousLabelModifier"));
            if (!previousLabelModifierValue.isUndefined()) {
                if (previousLabelModifierValue.isString()) {
                    preferences.m_values.previousLabelModifiers = modifiersFromString(
                        previousLabelModifierValue.toString(), QStringLiteral("input.previousLabelModifier"),
                        preferences.m_values.previousLabelModifiers,
                        AppPreferenceWarningType::PreviousLabelModifierInvalid, warnings);
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::PreviousLabelModifierInvalid,
                                                QStringLiteral("input.previousLabelModifier")));
                }
            }

            readShortcuts(input, preferences.m_values, warnings);
        }
    }

    const QJsonValue backupPathValue = root.value(QStringLiteral("backupPath"));
    if (!backupPathValue.isUndefined()) {
        if (backupPathValue.isString()) {
            const QString backupPath = backupPathValue.toString().trimmed();
            if (!backupPath.isEmpty()) {
                preferences.m_values.backupPath = backupPath;
            }
            else {
                warnings.append(
                    makeWarning(AppPreferenceWarningType::BackupPathWrongType, QStringLiteral("backupPath")));
            }
        }
        else {
            warnings.append(makeWarning(AppPreferenceWarningType::BackupPathWrongType, QStringLiteral("backupPath")));
        }
    }

    preferences.m_values.backupIntervalSeconds = positiveIntegerFromJsonValue(
        root, QStringLiteral("backupIntervalSeconds"), QStringLiteral("backupIntervalSeconds"),
        preferences.m_values.backupIntervalSeconds, 1, 86400, AppPreferenceWarningType::BackupIntervalWrongType,
        AppPreferenceWarningType::BackupIntervalOutOfRange, warnings);

    preferences.m_values.backupMaximumCount = positiveIntegerFromJsonValue(
        root, QStringLiteral("backupMaximumCount"), QStringLiteral("backupMaximumCount"),
        preferences.m_values.backupMaximumCount, 0, 10000, AppPreferenceWarningType::BackupRetentionInvalid,
        AppPreferenceWarningType::BackupRetentionInvalid, warnings);

    std::optional<QVector<LabelGroupStyle>> groupStyles = groupStylesFromJsonValue(
        root.value(QStringLiteral("groupStyles")), preferences.m_values.labelMarkerDiameterPixels,
        preferences.m_values.labelMarkerFontPointSize, warnings);
    if (groupStyles.has_value()) {
        preferences.m_values.groupStyles = std::move(groupStyles.value());
    }

    const auto duplicates = preferences.conflictingImageReviewShortcuts();
    for (const auto& setting : shortcutSettings) {
        const auto key = QString::fromLatin1(setting.key);
        if (duplicates.contains(key)) {
            preferences.m_values.*setting.field = {};
            warnings.append(makeWarning(AppPreferenceWarningType::ImageReviewShortcutConflict, key));
        }
    }
    for (const auto& key : preferences.conflictingSearchShortcuts())
        warnings.append(makeWarning(AppPreferenceWarningType::SearchShortcutConflict, key));
    for (const int index : preferences.invalidSymbolShortcuts()) {
        auto& binding =
            index < 0 ? preferences.m_values.symbolPickerShortcut : preferences.m_values.specialSymbols[index].shortcut;
        binding = QKeySequence{};
        warnings.append(makeWarning(AppPreferenceWarningType::SymbolShortcutInvalid,
                                    index < 0 ? QStringLiteral("input.symbolPickerShortcut")
                                              : QStringLiteral("specialSymbols[%1]").arg(index)));
    }
    return {preferences, warnings};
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

QString AppPreferences::defaultFilePath()
{
    return preferenceFilePathForWriting();
}

AppPreferences AppPreferences::load()
{
    return loadWithDiagnostics().preferences;
}

AppPreferencesLoadResult AppPreferences::loadWithDiagnostics()
{
    return loadFromFile(preferenceFilePathForReading());
}

AppPreferencesLoadResult AppPreferences::loadFromFile(const QString& path)
{
    if (!QFile::exists(path)) {
        return {AppPreferences{}, {}};
    }

    QFile file(path);
    if (!file.open(QIODevice::ReadOnly)) {
        AppPreferences preferences;
        QVector<AppPreferenceWarning> warnings;
        warnings.append(makeWarning(AppPreferenceWarningType::FileNotReadable));
        return {preferences, warnings};
    }

    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(file.readAll(), &parseError);
    return loadFromDocument(document, &parseError);
}

AppPreferencesLoadResult AppPreferences::loadFromJson(const QByteArray& json)
{
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(json, &parseError);
    return loadFromDocument(document, &parseError);
}

QJsonDocument AppPreferences::toJsonDocument() const
{
    QJsonObject appearance;
    appearance.insert(QStringLiteral("style"), colorSchemeName(m_values.colorScheme));
    appearance.insert(QStringLiteral("language"), m_values.applicationLanguage);

    QJsonObject automation;
    automation.insert(QStringLiteral("showRunLog"), m_values.showAutomationRunLog);
    QJsonObject automationPython;
    automationPython.insert(QStringLiteral("command"), m_values.automationPythonCommand);
    QJsonArray automationPythonArguments;
    for (const QString& argument : m_values.automationPythonArguments) {
        automationPythonArguments.append(argument);
    }
    automationPython.insert(QStringLiteral("arguments"), automationPythonArguments);
    automationPython.insert(QStringLiteral("autoInstallRequirements"), m_values.automationAutoInstallRequirements);
    automationPython.insert(QStringLiteral("pipIndexUrl"), m_values.automationPipIndexUrl);
    automation.insert(QStringLiteral("python"), automationPython);
    QJsonObject automationShortcuts;
    for (auto it = m_values.automationShortcuts.constBegin(); it != m_values.automationShortcuts.constEnd(); ++it) {
        if (!it.value().isEmpty()) {
            automationShortcuts.insert(it.key(), it.value().toString(QKeySequence::PortableText));
        }
    }
    automation.insert(QStringLiteral("shortcuts"), automationShortcuts);

    QJsonObject labelMarker;
    labelMarker.insert(QStringLiteral("diameter"), m_values.labelMarkerDiameterPixels);
    labelMarker.insert(QStringLiteral("fontPointSize"), m_values.labelMarkerFontPointSize);

    QJsonObject labelTable;
    labelTable.insert(QStringLiteral("fontFamily"), m_values.labelTableFontFamily);
    labelTable.insert(QStringLiteral("fontPointSize"), m_values.labelTableFontPointSize);
    labelTable.insert(QStringLiteral("preserveLineBreaks"), m_values.labelTablePreserveLineBreaks);
    labelTable.insert(QStringLiteral("maxTextRows"), m_values.labelTableMaxTextRows);

    QJsonObject labelTextEditor;
    labelTextEditor.insert(QStringLiteral("fontFamily"), m_values.labelTextEditorFontFamily);
    labelTextEditor.insert(QStringLiteral("fontPointSize"), m_values.labelTextEditorFontPointSize);

    QJsonObject markerTextBubble;
    markerTextBubble.insert(QStringLiteral("fontFamily"), m_values.markerTextBubbleFontFamily);
    markerTextBubble.insert(QStringLiteral("fontPointSize"), m_values.markerTextBubbleFontPointSize);
    markerTextBubble.insert(QStringLiteral("opacity"), m_values.markerTextBubbleOpacity);
    markerTextBubble.insert(QStringLiteral("maxLineCharacters"), m_values.markerTextBubbleMaxLineCharacters);

    QJsonObject canvasLabelTextEditor;
    canvasLabelTextEditor.insert(QStringLiteral("opacity"), m_values.canvasLabelTextEditorOpacity);

    QJsonObject proofreading;
    proofreading.insert(QStringLiteral("textDiffCleanup"), textDiffCleanupModeToString(m_values.textDiffCleanupMode));

    QJsonObject input;
    input.insert(QStringLiteral("moveLabelModifier"), modifiersToString(m_values.moveLabelModifiers));
    input.insert(QStringLiteral("previousLabelModifier"), modifiersToString(m_values.previousLabelModifiers));
    for (const auto& setting : shortcutSettings)
        input.insert(QString::fromLatin1(setting.key), (m_values.*setting.field).toString(QKeySequence::PortableText));

    QJsonObject root;
    root.insert(QStringLiteral("appearance"), appearance);
    root.insert(QStringLiteral("automation"), automation);
    root.insert(QStringLiteral("backupIntervalSeconds"), m_values.backupIntervalSeconds);
    root.insert(QStringLiteral("backupMaximumCount"), m_values.backupMaximumCount);
    root.insert(QStringLiteral("backupPath"), m_values.backupPath);
    root.insert(QStringLiteral("canvasLabelTextEditor"), canvasLabelTextEditor);
    root.insert(QStringLiteral("groupStyles"), groupStylesToJsonArray(m_values.groupStyles));
    root.insert(QStringLiteral("input"), input);
    QJsonArray symbols;
    for (const auto& entry : m_values.specialSymbols)
        symbols.append(QJsonObject{{"text", entry.text},
                                   {"name", entry.name},
                                   {"shortcut", entry.shortcut.toString(QKeySequence::PortableText)}});
    root.insert(QStringLiteral("specialSymbols"), symbols);
    root.insert(QStringLiteral("labelMarker"), labelMarker);
    root.insert(QStringLiteral("labelTable"), labelTable);
    root.insert(QStringLiteral("labelTextEditor"), labelTextEditor);
    root.insert(QStringLiteral("markerTextBubble"), markerTextBubble);
    root.insert(QStringLiteral("proofreading"), proofreading);
    return QJsonDocument(root);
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
