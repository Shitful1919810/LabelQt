#pragma once

#include "core/AppPreferences.h"

namespace labelqt::core::detail {

// Serialization, parsing and conflict checks must use the same binding order.
enum class ShortcutUsage { MainWindow, ImageReview, SymbolPicker };

struct ShortcutSetting {
    const char* key;
    QKeySequence AppPreferencesValues::* field;
    AppPreferenceWarningType invalid;
    ShortcutUsage usage{ShortcutUsage::MainWindow};
};

inline constexpr ShortcutSetting shortcutSettings[] = {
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

} // namespace labelqt::core::detail
