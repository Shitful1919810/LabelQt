#include "core/AppPreferences.h"
#include "core/ShortcutSettings.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonParseError>
#include <cmath>
#include <optional>
#include <type_traits>
#include <utility>

namespace labelqt::core {
using detail::shortcutSettings;
using detail::ShortcutUsage;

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

template <typename Number>
Number readNumber(const QJsonObject& object, const QString& key, const QString& displayKey, Number fallback,
                  Number minimum, Number maximum, AppPreferenceWarningType wrongType,
                  AppPreferenceWarningType outOfRange, QVector<AppPreferenceWarning>& warnings)
{
    const auto value = object.value(key);
    if (value.isUndefined())
        return fallback;
    if (!value.isDouble()) {
        warnings.append(makeWarning(wrongType, displayKey));
        return fallback;
    }
    const double number = value.toDouble();
    if (number < minimum || number > maximum || (std::is_integral_v<Number> && std::floor(number) != number)) {
        warnings.append(makeWarning(outOfRange, displayKey));
        return fallback;
    }
    return static_cast<Number>(number);
}

void readFont(const QJsonObject& section, const QString& name, QString& family, double& pointSize,
              AppPreferenceWarningType familyType, AppPreferenceWarningType sizeType,
              AppPreferenceWarningType sizeRange, QVector<AppPreferenceWarning>& warnings)
{
    const auto value = section.value(QStringLiteral("fontFamily"));
    if (value.isString())
        family = value.toString().trimmed();
    else if (!value.isUndefined())
        warnings.append(makeWarning(familyType, name + QStringLiteral(".fontFamily")));
    pointSize = readNumber(section, QStringLiteral("fontPointSize"), name + QStringLiteral(".fontPointSize"), pointSize,
                           0.0, 256.0, sizeType, sizeRange, warnings);
}

struct MarkerShapeEntry {
    MarkerShape shape;
    QLatin1StringView key;
};
constexpr MarkerShapeEntry markerShapes[] = {
    {MarkerShape::Circle, QLatin1StringView("circle")},   {MarkerShape::Square, QLatin1StringView("square")},
    {MarkerShape::Diamond, QLatin1StringView("diamond")}, {MarkerShape::Hexagon, QLatin1StringView("hexagon")},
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
        warnings.append(
            makeWarning(AppPreferenceWarningType::AppearanceStyleWrongType, QStringLiteral("appearance.style")));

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

        groupStyle.markerDiameter = readNumber(
            groupStyleObject, QStringLiteral("markerDiameter"), QStringLiteral("groupStyles[%1].markerDiameter").arg(i),
            groupStyle.markerDiameter, 1.0, 256.0, AppPreferenceWarningType::GroupStyleMarkerSizeWrongType,
            AppPreferenceWarningType::GroupStyleMarkerSizeOutOfRange, warnings);
        groupStyle.fontPointSize = readNumber(
            groupStyleObject, QStringLiteral("fontPointSize"), QStringLiteral("groupStyles[%1].fontPointSize").arg(i),
            groupStyle.fontPointSize, 0.1, 256.0, AppPreferenceWarningType::GroupStyleMarkerSizeWrongType,
            AppPreferenceWarningType::GroupStyleMarkerSizeOutOfRange, warnings);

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
void readAutomation(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue automationValue = root.value(QStringLiteral("automation"));
    if (!automationValue.isUndefined()) {
        if (!automationValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::AutomationNotObject));
        }
        else {
            const QJsonValue showRunLogValue = automationValue.toObject().value(QStringLiteral("showRunLog"));
            if (!showRunLogValue.isUndefined()) {
                if (showRunLogValue.isBool()) {
                    values.showAutomationRunLog = showRunLogValue.toBool();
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
                            values.automationPythonCommand = commandValue.toString().trimmed();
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
                                values.automationPythonArguments.append(arguments.at(i).toString());
                            }
                        }
                    }

                    const QJsonValue autoInstallValue = python.value(QStringLiteral("autoInstallRequirements"));
                    if (!autoInstallValue.isUndefined()) {
                        if (autoInstallValue.isBool()) {
                            values.automationAutoInstallRequirements = autoInstallValue.toBool();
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
                            values.automationPipIndexUrl = pipIndexValue.toString().trimmed();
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
                        values.automationShortcuts.insert(scriptId, shortcut);
                    }
                }
            }
        }
    }
}

void readAppearance(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue appearanceValue = root.value(QStringLiteral("appearance"));
    if (!appearanceValue.isUndefined()) {
        if (!appearanceValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::AppearanceNotObject));
        }
        else {
            values.colorScheme = readColorScheme(appearanceValue.toObject(), warnings);
            const QJsonValue languageValue = appearanceValue.toObject().value(QStringLiteral("language"));
            if (!languageValue.isUndefined()) {
                if (languageValue.isString()) {
                    values.applicationLanguage = languageValue.toString().trimmed();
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
                    values.textDiffCleanupMode =
                        textDiffCleanupModeFromString(textDiffCleanupValue.toString(), values.textDiffCleanupMode,
                                                      QStringLiteral("proofreading.textDiffCleanup"), warnings);
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::TextDiffCleanupModeInvalid,
                                                QStringLiteral("proofreading.textDiffCleanup")));
                }
            }
        }
    }
}

void readMarkers(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue labelMarkerValue = root.value(QStringLiteral("labelMarker"));
    if (!labelMarkerValue.isUndefined()) {
        if (!labelMarkerValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::LabelMarkerNotObject));
        }
        else {
            const QJsonObject labelMarker = labelMarkerValue.toObject();
            values.labelMarkerDiameterPixels =
                readNumber(labelMarker, QStringLiteral("diameter"), QStringLiteral("labelMarker.diameter"),
                           values.labelMarkerDiameterPixels, 1.0, 256.0, AppPreferenceWarningType::MarkerSizeWrongType,
                           AppPreferenceWarningType::MarkerSizeOutOfRange, warnings);
            values.labelMarkerFontPointSize =
                readNumber(labelMarker, QStringLiteral("fontPointSize"), QStringLiteral("labelMarker.fontPointSize"),
                           values.labelMarkerFontPointSize, 0.1, 256.0, AppPreferenceWarningType::MarkerSizeWrongType,
                           AppPreferenceWarningType::MarkerSizeOutOfRange, warnings);
        }
    }
}

void readLabelTable(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue labelTableValue = root.value(QStringLiteral("labelTable"));
    if (!labelTableValue.isUndefined()) {
        if (!labelTableValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::LabelTableNotObject));
        }
        else {
            const QJsonObject labelTable = labelTableValue.toObject();
            const auto preserve = labelTable.value(QStringLiteral("preserveLineBreaks"));
            if (preserve.isBool())
                values.labelTablePreserveLineBreaks = preserve.toBool();
            else if (!preserve.isUndefined())
                warnings.append(makeWarning(AppPreferenceWarningType::LabelTableLineBreaksWrongType));
            values.labelTableMaxTextRows = readNumber(
                labelTable, QStringLiteral("maxTextRows"), QStringLiteral("labelTable.maxTextRows"),
                values.labelTableMaxTextRows, 1, 50, AppPreferenceWarningType::LabelTableMaxTextRowsWrongType,
                AppPreferenceWarningType::LabelTableMaxTextRowsOutOfRange, warnings);

            readFont(labelTable, QStringLiteral("labelTable"), values.labelTableFontFamily,
                     values.labelTableFontPointSize, AppPreferenceWarningType::LabelTableFontFamilyWrongType,
                     AppPreferenceWarningType::LabelTableFontPointSizeWrongType,
                     AppPreferenceWarningType::LabelTableFontPointSizeOutOfRange, warnings);
        }
    }
}

void readEditors(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue labelTextEditorValue = root.value(QStringLiteral("labelTextEditor"));
    if (!labelTextEditorValue.isUndefined()) {
        if (!labelTextEditorValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::LabelTextEditorNotObject));
        }
        else {
            const QJsonObject labelTextEditor = labelTextEditorValue.toObject();
            readFont(labelTextEditor, QStringLiteral("labelTextEditor"), values.labelTextEditorFontFamily,
                     values.labelTextEditorFontPointSize, AppPreferenceWarningType::LabelTextEditorFontFamilyWrongType,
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
            readFont(markerTextBubble, QStringLiteral("markerTextBubble"), values.markerTextBubbleFontFamily,
                     values.markerTextBubbleFontPointSize,
                     AppPreferenceWarningType::MarkerTextBubbleFontFamilyWrongType,
                     AppPreferenceWarningType::MarkerTextBubbleFontPointSizeWrongType,
                     AppPreferenceWarningType::MarkerTextBubbleFontPointSizeOutOfRange, warnings);
            values.markerTextBubbleOpacity = readNumber(
                markerTextBubble, QStringLiteral("opacity"), QStringLiteral("markerTextBubble.opacity"),
                values.markerTextBubbleOpacity, 0.0, 1.0, AppPreferenceWarningType::MarkerTextBubbleOpacityWrongType,
                AppPreferenceWarningType::MarkerTextBubbleOpacityOutOfRange, warnings);
            values.markerTextBubbleMaxLineCharacters = readNumber(
                markerTextBubble, QStringLiteral("maxLineCharacters"),
                QStringLiteral("markerTextBubble.maxLineCharacters"), values.markerTextBubbleMaxLineCharacters, 1, 200,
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
            values.canvasLabelTextEditorOpacity =
                readNumber(canvasLabelTextEditor, QStringLiteral("opacity"),
                           QStringLiteral("canvasLabelTextEditor.opacity"), values.canvasLabelTextEditorOpacity, 0.0,
                           1.0, AppPreferenceWarningType::CanvasLabelTextEditorOpacityWrongType,
                           AppPreferenceWarningType::CanvasLabelTextEditorOpacityOutOfRange, warnings);
        }
    }
}

void readInput(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    readSymbols(root.value("specialSymbols"), values, warnings);
    const QJsonValue inputValue = root.value(QStringLiteral("input"));
    if (!inputValue.isUndefined()) {
        if (!inputValue.isObject()) {
            warnings.append(makeWarning(AppPreferenceWarningType::InputNotObject));
        }
        else {
            const QJsonValue moveLabelModifierValue = inputValue.toObject().value(QStringLiteral("moveLabelModifier"));
            if (!moveLabelModifierValue.isUndefined()) {
                if (moveLabelModifierValue.isString()) {
                    values.moveLabelModifiers = modifiersFromString(
                        moveLabelModifierValue.toString(), QStringLiteral("input.moveLabelModifier"),
                        values.moveLabelModifiers, AppPreferenceWarningType::MoveLabelModifierInvalid, warnings);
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
                    values.previousLabelModifiers = modifiersFromString(
                        previousLabelModifierValue.toString(), QStringLiteral("input.previousLabelModifier"),
                        values.previousLabelModifiers, AppPreferenceWarningType::PreviousLabelModifierInvalid,
                        warnings);
                }
                else {
                    warnings.append(makeWarning(AppPreferenceWarningType::PreviousLabelModifierInvalid,
                                                QStringLiteral("input.previousLabelModifier")));
                }
            }

            readShortcuts(input, values, warnings);
        }
    }
}

void readBackup(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    const QJsonValue backupPathValue = root.value(QStringLiteral("backupPath"));
    if (!backupPathValue.isUndefined()) {
        if (backupPathValue.isString()) {
            const QString backupPath = backupPathValue.toString().trimmed();
            if (!backupPath.isEmpty()) {
                values.backupPath = backupPath;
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

    values.backupIntervalSeconds =
        readNumber(root, QStringLiteral("backupIntervalSeconds"), QStringLiteral("backupIntervalSeconds"),
                   values.backupIntervalSeconds, 1, 86400, AppPreferenceWarningType::BackupIntervalWrongType,
                   AppPreferenceWarningType::BackupIntervalOutOfRange, warnings);

    values.backupMaximumCount =
        readNumber(root, QStringLiteral("backupMaximumCount"), QStringLiteral("backupMaximumCount"),
                   values.backupMaximumCount, 0, 10000, AppPreferenceWarningType::BackupRetentionInvalid,
                   AppPreferenceWarningType::BackupRetentionInvalid, warnings);
}

void readGroupStyles(const QJsonObject& root, AppPreferencesValues& values, QVector<AppPreferenceWarning>& warnings)
{
    std::optional<QVector<LabelGroupStyle>> groupStyles =
        groupStylesFromJsonValue(root.value(QStringLiteral("groupStyles")), values.labelMarkerDiameterPixels,
                                 values.labelMarkerFontPointSize, warnings);
    if (groupStyles.has_value()) {
        values.groupStyles = std::move(groupStyles.value());
    }
}

} // namespace

AppPreferencesLoadResult AppPreferences::loadFromJson(const QByteArray& json)
{
    QJsonParseError error;
    const auto document = QJsonDocument::fromJson(json, &error);
    if (error.error != QJsonParseError::NoError)
        return {{}, {makeWarning(AppPreferenceWarningType::InvalidJson, {}, error.errorString())}};
    return loadFromDocument(document);
}

AppPreferencesLoadResult AppPreferences::loadFromDocument(const QJsonDocument& document)
{
    AppPreferences preferences;
    QVector<AppPreferenceWarning> warnings;

    if (!document.isObject()) {
        warnings.append(makeWarning(AppPreferenceWarningType::RootNotObject));
        return {preferences, warnings};
    }

    const QJsonObject root = document.object();
    readAutomation(root, preferences.m_values, warnings);
    readAppearance(root, preferences.m_values, warnings);
    readMarkers(root, preferences.m_values, warnings);
    readLabelTable(root, preferences.m_values, warnings);
    readEditors(root, preferences.m_values, warnings);
    readInput(root, preferences.m_values, warnings);
    readBackup(root, preferences.m_values, warnings);
    readGroupStyles(root, preferences.m_values, warnings);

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

} // namespace labelqt::core
