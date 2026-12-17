#include "ui/preferences/PreferenceWarningLabel.h"

PreferenceWarningLabel::PreferenceWarningLabel(QWidget* parent) : QLabel(parent)
{
    setTextFormat(Qt::PlainText);
    setStyleSheet(QStringLiteral("QLabel { color: #b26a00; font-weight: 600; }"));
    hide();
}

void PreferenceWarningLabel::setWarnings(const QVector<labelqt::core::AppPreferenceWarning>& warnings)
{
    QStringList messages;
    messages.reserve(warnings.size());
    for (const auto& warning : warnings)
        messages.append(message(warning));
    setText(messages.isEmpty() ? QString{} : tr("Preference warnings"));
    setToolTip(messages.join(QLatin1Char('\n')));
    setVisible(!messages.isEmpty());
}

QString PreferenceWarningLabel::message(const labelqt::core::AppPreferenceWarning& warning)
{
    using labelqt::core::AppPreferenceWarningType;

    switch (warning.type) {
    case AppPreferenceWarningType::FileNotReadable:
        return tr("Could not read preference.json; using default preferences.");
    case AppPreferenceWarningType::InvalidJson:
        return tr("preference.json is not valid JSON: %1; using default preferences.").arg(warning.detail);
    case AppPreferenceWarningType::RootNotObject:
        return tr("preference.json must contain a JSON object; using default preferences.");
    case AppPreferenceWarningType::AppearanceNotObject:
        return tr("appearance must be a JSON object; using default appearance preferences.");
    case AppPreferenceWarningType::AppearanceStyleWrongType:
    case AppPreferenceWarningType::LabelTableFontFamilyWrongType:
    case AppPreferenceWarningType::LabelTextEditorFontFamilyWrongType:
    case AppPreferenceWarningType::MarkerTextBubbleFontFamilyWrongType:
        return tr("%1 must be a string; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::AppearanceLanguageWrongType:
        return tr("%1 must be a string; using the system language.").arg(warning.key);
    case AppPreferenceWarningType::ProofreadingNotObject:
        return tr("proofreading must be a JSON object; using default proofreading preferences.");
    case AppPreferenceWarningType::TextDiffCleanupModeInvalid:
        return tr("%1 must be auto, semantic, or raw; using automatic text diff cleanup.").arg(warning.key);
    case AppPreferenceWarningType::AutomationNotObject:
        return tr("automation must be a JSON object; using default automation preferences.");
    case AppPreferenceWarningType::AutomationShowRunLogWrongType:
        return tr("%1 must be true or false; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonNotObject:
        return tr("%1 must be a JSON object; using default Python automation settings.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonCommandWrongType:
        return tr("%1 must be a string; using automatic Python detection.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonArgumentsNotArray:
        return tr("%1 must be an array; ignoring Python arguments.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonArgumentWrongType:
        return tr("%1 entry %2 must be a string; ignoring this Python argument.")
            .arg(warning.key)
            .arg(warning.index + 1);
    case AppPreferenceWarningType::AutomationPythonAutoInstallRequirementsWrongType:
        return tr("%1 must be true or false; requirements will not be installed automatically.").arg(warning.key);
    case AppPreferenceWarningType::AutomationPythonPipIndexUrlWrongType:
        return tr("%1 must be a string; using the pip default index.").arg(warning.key);
    case AppPreferenceWarningType::AutomationShortcutsNotObject:
        return tr("%1 must be a JSON object; ignoring automation shortcuts.").arg(warning.key);
    case AppPreferenceWarningType::AutomationShortcutInvalid:
        return tr("%1 must be a valid shortcut string; ignoring this automation shortcut.").arg(warning.key);
    case AppPreferenceWarningType::SpecialSymbolInvalid:
        return tr("Invalid special symbol data: %1.").arg(warning.key);
    case AppPreferenceWarningType::SymbolShortcutInvalid:
        return tr("Invalid or conflicting symbol shortcut disabled: %1.").arg(warning.key);
    case AppPreferenceWarningType::LabelMarkerNotObject:
        return tr("labelMarker must be a JSON object; using default marker preferences.");
    case AppPreferenceWarningType::MarkerSizeWrongType:
    case AppPreferenceWarningType::MarkerSizeOutOfRange:
    case AppPreferenceWarningType::GroupStyleMarkerSizeWrongType:
    case AppPreferenceWarningType::GroupStyleMarkerSizeOutOfRange:
        return tr("%1 must be a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTableNotObject:
        return tr("labelTable must be a JSON object; using default label table preferences.");
    case AppPreferenceWarningType::LabelTableLineBreaksWrongType:
        return tr("labelTable.preserveLineBreaks must be true or false. Using compact display.");
    case AppPreferenceWarningType::LabelTableMaxTextRowsWrongType:
    case AppPreferenceWarningType::LabelTableMaxTextRowsOutOfRange:
    case AppPreferenceWarningType::MarkerTextBubbleMaxLineCharactersWrongType:
    case AppPreferenceWarningType::MarkerTextBubbleMaxLineCharactersOutOfRange:
    case AppPreferenceWarningType::BackupIntervalWrongType:
    case AppPreferenceWarningType::BackupIntervalOutOfRange:
        return tr("%1 must be a positive integer; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTableFontPointSizeWrongType:
    case AppPreferenceWarningType::LabelTableFontPointSizeOutOfRange:
    case AppPreferenceWarningType::LabelTextEditorFontPointSizeWrongType:
    case AppPreferenceWarningType::LabelTextEditorFontPointSizeOutOfRange:
    case AppPreferenceWarningType::MarkerTextBubbleFontPointSizeWrongType:
    case AppPreferenceWarningType::MarkerTextBubbleFontPointSizeOutOfRange:
        return tr("%1 must be zero or a positive number; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::LabelTextEditorNotObject:
        return tr("labelTextEditor must be a JSON object; using default text editor preferences.");
    case AppPreferenceWarningType::MarkerTextBubbleNotObject:
        return tr("markerTextBubble must be a JSON object; using default marker text bubble preferences.");
    case AppPreferenceWarningType::MarkerTextBubbleOpacityWrongType:
    case AppPreferenceWarningType::MarkerTextBubbleOpacityOutOfRange:
    case AppPreferenceWarningType::CanvasLabelTextEditorOpacityWrongType:
    case AppPreferenceWarningType::CanvasLabelTextEditorOpacityOutOfRange:
        return tr("%1 must be a number between 0 and 1; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::CanvasLabelTextEditorNotObject:
        return tr("canvasLabelTextEditor must be a JSON object; using default canvas label editor preferences.");
    case AppPreferenceWarningType::GroupStylesNotArray:
        return tr("groupStyles must be an array; group styles will use defaults.");
    case AppPreferenceWarningType::GroupStyleNotObject:
        return tr("groupStyles[%1] must be a JSON object; this group style will use defaults.").arg(warning.index);
    case AppPreferenceWarningType::InvalidGroupStyleColor:
        return tr("groupStyles[%1].groupColor is not a valid color; this color was skipped.").arg(warning.index);
    case AppPreferenceWarningType::GroupStyleMarkerStyleInvalid:
        return tr("Unknown groupStyles[%1].markerStyle. Using the default shape.").arg(warning.index);
    case AppPreferenceWarningType::InputNotObject:
        return tr("input must be a JSON object; using default input preferences.");
    case AppPreferenceWarningType::MoveLabelModifierInvalid:
    case AppPreferenceWarningType::PreviousLabelModifierInvalid:
        return tr("%1 must be a modifier name or modifier combination; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::ImageReviewShortcutConflict:
        return tr("Conflicting image review shortcut disabled: %1").arg(warning.key);
    case AppPreferenceWarningType::UndoShortcutInvalid:
    case AppPreferenceWarningType::RedoShortcutInvalid:
    case AppPreferenceWarningType::NextLabelShortcutInvalid:
    case AppPreferenceWarningType::AlternatePreviousLabelShortcutInvalid:
    case AppPreferenceWarningType::AlternateNextLabelShortcutInvalid:
    case AppPreferenceWarningType::PreviousPageShortcutInvalid:
    case AppPreferenceWarningType::NextPageShortcutInvalid:
    case AppPreferenceWarningType::EditLabelTextShortcutInvalid:
    case AppPreferenceWarningType::CommitLabelTextShortcutInvalid:
    case AppPreferenceWarningType::DeleteLabelShortcutInvalid:
    case AppPreferenceWarningType::FindProjectShortcutInvalid:
    case AppPreferenceWarningType::NextSearchMatchShortcutInvalid:
    case AppPreferenceWarningType::PreviousSearchMatchShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewSaveIssueShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewNextCategoryShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewMarkShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewPreviousPageShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewNextPageShortcutInvalid:
    case AppPreferenceWarningType::ImageReviewHoldShortcutInvalid:
        return tr("%1 must be a valid key sequence; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::BackupPathWrongType:
        return tr("%1 must be a non-empty string; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::BackupRetentionInvalid:
        return tr("%1 must be an integer from 0 to 10000; using the default value.").arg(warning.key);
    case AppPreferenceWarningType::SearchShortcutConflict:
        return tr("Conflicting search shortcut disabled: %1").arg(warning.key);
    }

    return tr("Unknown preference warning.");
}
