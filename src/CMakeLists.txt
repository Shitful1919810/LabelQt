set(LABELQT_CORE_SOURCES
    core/AppPreferences.cpp
    core/PreferenceJson.cpp
    core/ShortcutSettings.h
    core/AtomicFileWriter.cpp
    core/CommandLineUtils.cpp
    core/CommandLineUtils.h
    core/ImageNameOrder.h
    core/imagereview/ReviewMapping.cpp
    core/imagereview/ReviewState.cpp
    core/Label.cpp
    core/LabelPlusDocument.cpp
    core/Project.cpp
    core/ProjectIdentityService.cpp
    core/ProjectMetadataService.cpp
    core/ProjectMetadataService.h
    core/RuntimePaths.cpp
    core/RuntimePaths.h
    core/TextDiffCleanupMode.h
    core/TranslationManager.cpp
    core/UndoStack.cpp
)

set(LABELQT_SERVICE_SOURCES
    services/imagereview/ReviewSource.cpp
    services/imagereview/ReviewInventory.cpp
    services/transfer/TransferSupport.cpp
    services/imagereview/ReviewRecord.cpp
    services/imagereview/ReviewRevision.cpp
    services/imagereview/ReviewIntake.cpp
    services/imagereview/ReviewFeedback.cpp
    services/imagereview/FeedbackImage.cpp
    services/imagereview/ImageReviewReportService.cpp
    services/imagereview/ReviewReport.cpp
    services/imagereview/ReviewReportWriter.cpp
    services/imagereview/ReviewReportPdf.cpp
    services/imagereview/ReviewReportHtml.cpp
    services/imagereview/ReviewBookmark.cpp
    services/imagereview/ImageReviewSession.cpp
    services/imagereview/ImageReviewSession.h
    services/imagereview/ReviewPairingDraft.h
    services/imagereview/ReviewPairingDraft.cpp
    services/imagereview/ReviewPageList.cpp
    services/imagereview/ImageReviewPair.cpp
    services/imagereview/ImageReviewPair.h
    services/io/ImagePageCache.cpp
    services/io/FileRenameTransaction.cpp
    services/io/FileRevision.cpp
    services/io/ProjectFileTransaction.cpp
    services/io/ProjectFileTransaction.h
    services/io/ProjectFileMonitor.cpp
    services/io/ProjectFileMonitor.h
    services/io/ImagePageCache.h
    services/io/RenameDirectoryLocks.h
    services/label/LabelClipboardService.cpp
    services/label/LabelClipboardService.h
    services/label/LabelEditController.cpp
    services/label/LabelEditControllerBatch.cpp
    services/label/ProjectEditDelta.cpp
    services/label/ProjectTextSearchService.cpp
    services/label/LabelNavigator.cpp
    services/label/LabelVisibility.cpp
    services/label/LabelVisibility.h
    services/label/LabelPastePlanner.cpp
    services/label/LabelPastePlanner.h
    services/preferences/PreferenceStore.cpp
    services/project/PageSourceInfoService.cpp
    services/project/DocumentSessionGuard.h
    services/project/ProjectController.cpp
    services/project/ProjectCreationService.cpp
    services/project/ProjectRevisionTracker.cpp
    services/project/ProjectLocationService.cpp
    services/project/PageManagementDraft.cpp
    services/project/ProjectRecoveryService.cpp
    services/project/ProjectImageRenameService.cpp
    services/project/ProjectImageValidator.cpp
    services/project/ProjectMergeService.cpp
    services/project/ProjectPageOrderService.cpp
    services/project/ProjectWorkflowController.cpp
    services/project/SaveChangesDecision.cpp
    services/project/SaveChangesDecision.h
    services/project/SessionStateStore.cpp
    services/proofread/LabelSequenceDiffService.cpp
    services/proofread/LabelSequenceDiffService.h
    services/proofread/ProjectComparisonService.cpp
    services/proofread/ProjectComparisonService.h
    services/proofread/ProofreadReportService.cpp
    services/proofread/ProofreadReportService.h
    services/proofread/ProofreadReportContent.h
    services/proofread/ProofreadPdfReport.cpp
    services/proofread/ReviewChangeClassifier.cpp
    services/proofread/ReviewChangeClassifier.h
    services/proofread/ReviewMetadataService.cpp
    services/proofread/ReviewSessionService.cpp
    services/proofread/ReviewRoundService.cpp
    services/proofread/ReviewRoundEditService.cpp
    services/proofread/ReviewMetadataService.h
    services/proofread/TextDiffHtmlRenderer.cpp
    services/proofread/TextDiffHtmlRenderer.h
    services/proofread/TextDiffService.cpp
    services/proofread/TextDiffService.h
)

file(GLOB LABELQT_TRANSLATION_FILES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/../translations/labelqt_*.ts"
)
list(SORT LABELQT_TRANSLATION_FILES)

# Both frontends own one catalog. Scan translation input independently from build-target selection.
file(GLOB_RECURSE LABELQT_TRANSLATION_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/*.cpp"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/*.qml"
)

add_library(LabelQtShared STATIC
    ${LABELQT_CORE_SOURCES}
    ${LABELQT_SERVICE_SOURCES}
)
target_include_directories(LabelQtShared PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_compile_features(LabelQtShared PUBLIC cxx_std_23)
target_compile_definitions(LabelQtShared PRIVATE LABELQT_INSTALL_DATADIR="${CMAKE_INSTALL_FULL_DATADIR}/labelqt")
target_link_libraries(LabelQtShared
    PUBLIC Qt6::Core Qt6::Gui
    PRIVATE Qt6::Concurrent DiffMatchPatch ZLIB::ZLIB
)
set_target_properties(LabelQtShared PROPERTIES POSITION_INDEPENDENT_CODE ON)
labelqt_enable_warnings(LabelQtShared)

function(labelqt_add_archive target)
    add_library(LabelQtArchive STATIC
        ${PROJECT_SOURCE_DIR}/src/services/transfer/TransferArchive.cpp
        ${PROJECT_SOURCE_DIR}/src/services/transfer/ReviewArchive.cpp
    )
    target_link_libraries(LabelQtArchive PUBLIC LabelQtShared PRIVATE ${target} ZLIB::ZLIB)
    set_target_properties(LabelQtArchive PROPERTIES POSITION_INDEPENDENT_CODE ON)
    labelqt_enable_warnings(LabelQtArchive)
endfunction()

if(NOT ANDROID AND LibArchive_FOUND)
    labelqt_add_archive(LibArchive::LibArchive)
endif()

function(labelqt_add_icons target)
    set(directory "${PROJECT_SOURCE_DIR}/resources/lucide")
    file(GLOB icons CONFIGURE_DEPENDS "${directory}/*.svg")
    qt_add_resources(${target} "labelqt_icons"
        PREFIX "/icons" BASE "${directory}"
        OUTPUT_TARGETS icon_targets
        FILES ${icons} "${directory}/LICENSE"
    )
    foreach(icon_target IN LISTS icon_targets)
        set_target_properties(${icon_target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
    endforeach()
endfunction()

set(LABELQT_QT_NOTICES
    "${PROJECT_SOURCE_DIR}/LICENSES/Qt/NOTICE.txt"
    "${PROJECT_SOURCE_DIR}/LICENSES/Qt/LGPL-3.0-only.txt"
    "${PROJECT_SOURCE_DIR}/LICENSES/Qt/GPL-3.0-only.txt"
)

if(LABELQT_BUILD_MOBILE)
    add_subdirectory(mobile)
endif()

if(NOT LABELQT_BUILD_DESKTOP)
    return()
endif()

set(LABELQT_DESKTOP_SERVICE_SOURCES
    services/automation/AutomationProtocol.cpp
    services/automation/AutomationScopePlanner.cpp
    services/automation/ProjectTaskService.cpp
    services/automation/AutomationCommand.cpp
    services/automation/AutomationManifestParser.cpp
    services/automation/AutomationReview.cpp
    services/automation/AutomationPythonResolver.cpp
    services/automation/AutomationService.cpp
    services/automation/SecretStore.cpp
)

set(LABELQT_UI_SOURCES
    ui/automation/AutomationController.cpp
    ui/automation/AutomationParameterDialog.cpp
    ui/automation/AutomationReviewPanel.cpp
    ui/automation/AutomationScopeWidget.cpp
    ui/automation/AutomationRunDialog.cpp
    ui/automation/AutomationShortcutController.cpp
    ui/automation/AutomationShortcutEditorWidget.cpp
    ui/canvas/CanvasBottomBar.cpp
    ui/canvas/CanvasLabelItems.cpp
    ui/canvas/CanvasLabelTextEditController.cpp
    ui/canvas/CanvasLabelTextEditor.cpp
    ui/canvas/ImageCanvas.cpp
    ui/canvas/ImagePageViewController.cpp
    ui/imagereview/ReviewCanvas.cpp
    ui/imagereview/ReviewIssuePanel.cpp
    ui/imagereview/ReviewReportDialog.cpp
    ui/imagereview/ReviewIntakeDialog.cpp
    ui/imagereview/ReviewComparisonBar.cpp
    ui/imagereview/ReviewPageSidebar.cpp
    ui/imagereview/ReviewPairingDialog.cpp
    ui/imagereview/PairingTable.cpp
    ui/imagereview/PairingTable.h
    ui/imagereview/PairingPicker.cpp
    ui/imagereview/PairingPicker.h
    ui/imagereview/ReviewPreviewLoader.cpp
    ui/imagereview/ImageReviewWindow.cpp
    ui/labeltable/LabelEditDelegates.cpp
    ui/labeltable/LabelSelectionController.cpp
    ui/labeltable/LabelTableModel.cpp
    ui/labeltable/LabelTableView.cpp
    ui/labeltable/CurrentPageLabelContext.cpp
    ui/labeltable/CurrentPageLabelContext.h
    ui/EditorStateController.cpp
    ui/preferences/GroupStyleEditorWidget.cpp
    ui/preferences/PreferenceDialog.cpp
    ui/preferences/PreferenceWarningLabel.cpp
    ui/preferences/PreferenceDialogWidgets.cpp
    ui/preferences/SpecialSymbolEditorWidget.cpp
    ui/project/ImageRenamePreviewWidget.cpp
    ui/project/PageOrderDialog.cpp
    ui/project/PageThumbnailView.cpp
    ui/project/PageRepairPanel.cpp
    ui/project/PageOrderListModel.cpp
    ui/project/PageSelectorComboBox.cpp
    ui/project/ProjectMergeDialog.cpp
    ui/project/MergeCandidatePreview.cpp
    ui/project/ProjectViewController.cpp
    ui/project/ProjectRecoveryDialog.cpp
    ui/project/ProjectRecoveryController.cpp
    ui/project/ProjectExternalChangeController.cpp
    ui/search/ProjectSearchPanel.cpp
    ui/search/ProjectTextSearchModel.cpp
    ui/proofread/ProofreadChangesDialog.cpp
    ui/proofread/ProofreadReviewPanel.cpp
    ui/proofread/ProofreadNotesWidget.cpp
    ui/proofread/ReviewStatusDelegate.cpp
    ui/proofread/ProofreadChangeTableModel.cpp
    ui/proofread/ProofreadingController.cpp
    ui/widgets/CheckableFilterButton.cpp
    ui/widgets/BusyTaskDialog.cpp
    ui/widgets/BackgroundTask.h
    ui/widgets/BusyTaskDialog.h
    ui/widgets/DesktopStyle.cpp
    ui/widgets/DialogWindowUtils.cpp
    ui/widgets/DialogWindowUtils.h
    ui/widgets/GroupFilterComboBox.cpp
    ui/widgets/LicenseDialog.cpp
    ui/widgets/SpecialSymbolController.cpp
    ui/widgets/ThemeManager.cpp
    ui/widgets/WorkspaceTools.cpp
    ui/widgets/OperationMessageLabel.cpp
    ui/WorkspaceShell.cpp
    ui/labeltable/ViewportFittedTableColumns.cpp
    ui/MainWindow.cpp
    ui/MainWindowShortcutController.cpp
)

add_library(LabelQtDesktop STATIC
    ${LABELQT_DESKTOP_SERVICE_SOURCES}
    ${LABELQT_UI_SOURCES}
)
target_link_libraries(LabelQtDesktop
    PUBLIC LabelQtShared Qt6::Widgets
    PRIVATE Qt6::Concurrent Qt6Keychain::Qt6Keychain qlementine::qlementine
)
if(LABELQT_DESKTOP_ARCHIVES AND TARGET LabelQtArchive)
    target_link_libraries(LabelQtDesktop PRIVATE LabelQtArchive)
    target_compile_definitions(LabelQtDesktop PUBLIC LABELQT_DESKTOP_ARCHIVES)
endif()
set_target_properties(LabelQtDesktop PROPERTIES POSITION_INDEPENDENT_CODE ON)
labelqt_enable_warnings(LabelQtDesktop)
labelqt_add_icons(LabelQtDesktop)

qt_add_resources(LabelQtDesktop "desktop_notices"
    PREFIX "/notices" BASE "${PROJECT_SOURCE_DIR}"
    OUTPUT_TARGETS notice_targets
    FILES ${LABELQT_QT_NOTICES}
        "${PROJECT_SOURCE_DIR}/LICENSE.txt"
        "${PROJECT_SOURCE_DIR}/THIRD_PARTY_NOTICES.md"
        "${PROJECT_SOURCE_DIR}/third_party/qlementine/LICENSE"
        "${PROJECT_SOURCE_DIR}/third_party/diff-match-patch/LICENSE"
        "${PROJECT_SOURCE_DIR}/resources/themes/Inter-OFL.txt"
)
foreach(target IN LISTS notice_targets)
    set_target_properties(${target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endforeach()

qt_add_resources(LabelQtDesktop "automation_sdk"
    PREFIX "/automation"
    OUTPUT_TARGETS LABELQT_AUTOMATION_RESOURCE_TARGETS
    BASE "${CMAKE_CURRENT_SOURCE_DIR}/../sdk"
    FILES
        "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/labelqt/__init__.py"
        "${CMAKE_CURRENT_SOURCE_DIR}/../sdk/labelqt/runner.py"
)
foreach(resource_target IN LISTS LABELQT_AUTOMATION_RESOURCE_TARGETS)
    set_target_properties(${resource_target} PROPERTIES POSITION_INDEPENDENT_CODE ON)
endforeach()

qt_add_executable(LabelQt
    WIN32
    MACOSX_BUNDLE
    main.cpp
)

target_link_libraries(LabelQt PRIVATE LabelQtDesktop)
target_compile_definitions(LabelQt PRIVATE LABELQT_VERSION="${PROJECT_VERSION}")

# The static release packager stages only notices, never the Qt source archives.
set(LABELQT_NATIVE_NOTICES_DIR "" CACHE PATH "Native dependency notices for the standalone executable")
if(LABELQT_NATIVE_NOTICES_DIR)
    file(GLOB_RECURSE native_notices CONFIGURE_DEPENDS "${LABELQT_NATIVE_NOTICES_DIR}/*")
    if(NOT native_notices)
        message(FATAL_ERROR "No native notices found in ${LABELQT_NATIVE_NOTICES_DIR}")
    endif()
    qt_add_resources(LabelQt "native_notices"
        PREFIX "/notices/native" BASE "${LABELQT_NATIVE_NOTICES_DIR}"
        FILES ${native_notices}
    )
endif()

target_link_libraries(LabelQt PRIVATE Qt6::Svg)

if(COMMAND qt_add_translations)
    qt_add_translations(LabelQt
        SOURCES ${LABELQT_TRANSLATION_SOURCES}
        TS_FILES
            ${LABELQT_TRANSLATION_FILES}
        RESOURCE_PREFIX "/i18n"
    )
endif()

function(labelqt_add_runtime_files target_name runtime_target_name)
    add_custom_target(${runtime_target_name} ALL
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:${target_name}>"
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_CURRENT_SOURCE_DIR}/../preference.json"
            "$<TARGET_FILE_DIR:${target_name}>/preference.json"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:${target_name}>/scripts"
        COMMAND ${CMAKE_COMMAND} -E rm -rf
            "$<TARGET_FILE_DIR:${target_name}>/scripts/official"
        COMMAND ${CMAKE_COMMAND}
            "-DSOURCE_DIR=${CMAKE_CURRENT_SOURCE_DIR}/../scripts/official"
            "-DDEST_DIR=$<TARGET_FILE_DIR:${target_name}>/scripts/official"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/../cmake/SyncAutomationScripts.cmake"
        COMMAND ${CMAKE_COMMAND} -E make_directory
            "$<TARGET_FILE_DIR:${target_name}>/scripts/custom"
        COMMENT "Syncing runtime files for ${target_name}"
        VERBATIM
    )
    add_dependencies(${target_name} ${runtime_target_name})
endfunction()

if(NOT ANDROID)
    labelqt_add_runtime_files(LabelQt LabelQtRuntimeFiles)
endif()

if(WIN32 AND NOT LABELQT_ENABLE_WINDOWS_STATIC_RELEASE)
    find_program(WINDEPLOYQT_EXECUTABLE
        NAMES windeployqt
        HINTS "${Qt6_DIR}/../../../bin"
    )
    if(WINDEPLOYQT_EXECUTABLE)
        add_custom_target(deploy_windows
            COMMAND "${WINDEPLOYQT_EXECUTABLE}"
                "$<IF:$<CONFIG:Debug>,--debug,--release>"
                "$<TARGET_FILE:LabelQt>"
            DEPENDS LabelQt LabelQtRuntimeFiles
            COMMENT "Deploying Qt runtime dependencies with windeployqt"
            VERBATIM
        )
    else()
        message(WARNING "windeployqt was not found. Add the Qt bin directory to PATH to enable the deploy_windows target.")
    endif()
endif()

labelqt_enable_warnings(LabelQt)

set_target_properties(LabelQt PROPERTIES
    OUTPUT_NAME "labelqt"
    MACOSX_BUNDLE_BUNDLE_NAME "LabelQt"
    MACOSX_BUNDLE_GUI_IDENTIFIER "org.labelqt.LabelQt"
    MACOSX_BUNDLE_SHORT_VERSION_STRING "${PROJECT_VERSION}"
    MACOSX_BUNDLE_BUNDLE_VERSION "${PROJECT_VERSION}"
)

if(UNIX AND NOT APPLE AND NOT ANDROID)
    set_target_properties(LabelQt PROPERTIES
        POSITION_INDEPENDENT_CODE ON
        INSTALL_RPATH ""
    )
endif()

if(LABELQT_ENABLE_WINDOWS_STATIC_RELEASE)
    set_target_properties(LabelQt PROPERTIES OUTPUT_NAME "labelqt-static")
    # Export the resolved target path for the standalone Windows packager.
    file(GENERATE
        OUTPUT "${CMAKE_BINARY_DIR}/LabelQt-$<CONFIG>.path"
        CONTENT "$<TARGET_FILE:LabelQt>\n"
    )

    if(COMMAND qt_import_plugins AND TARGET Qt6::QWindowsIntegrationPlugin)
        qt_import_plugins(LabelQt INCLUDE Qt6::QWindowsIntegrationPlugin)
    endif()

    if(MSVC)
        set_target_properties(LabelQt PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    else()
        target_link_options(LabelQt PRIVATE -static -static-libgcc -static-libstdc++)
    endif()
endif()

if(ANDROID)
    return()
endif()

set(LABELQT_INSTALL_DOCDIR "${CMAKE_INSTALL_DATAROOTDIR}/doc/labelqt")
set(LABELQT_INSTALL_LICENSEDIR "${LABELQT_INSTALL_DOCDIR}/licenses")
set(LABELQT_INSTALL_APPDATADIR "${CMAKE_INSTALL_DATAROOTDIR}/labelqt")

install(TARGETS LabelQt
    BUNDLE DESTINATION .
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/../LICENSE.txt"
    "${CMAKE_CURRENT_SOURCE_DIR}/../THIRD_PARTY_NOTICES.md"
    DESTINATION "${LABELQT_INSTALL_DOCDIR}"
)

install(FILES
    ${LABELQT_QT_NOTICES}
    DESTINATION "${LABELQT_INSTALL_LICENSEDIR}/Qt"
)
install(FILES
    "${PROJECT_SOURCE_DIR}/third_party/qlementine/LICENSE"
    DESTINATION "${LABELQT_INSTALL_LICENSEDIR}"
    RENAME Qlementine-LICENSE.txt
)
install(FILES
    "${PROJECT_SOURCE_DIR}/resources/themes/Inter-OFL.txt"
    DESTINATION "${LABELQT_INSTALL_LICENSEDIR}"
)
install(FILES
    "${PROJECT_SOURCE_DIR}/resources/lucide/LICENSE"
    DESTINATION "${LABELQT_INSTALL_LICENSEDIR}"
    RENAME Lucide-LICENSE.txt
)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/../third_party/diff-match-patch/LICENSE"
    DESTINATION "${LABELQT_INSTALL_LICENSEDIR}"
    RENAME diff-match-patch-LICENSE.txt
)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/../resources/linux/org.labelqt.LabelQt.desktop"
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/applications"
)

install(FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/../resources/linux/org.labelqt.LabelQt.svg"
    DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/icons/hicolor/scalable/apps"
)

if(LABELQT_INSTALL_OFFICIAL_AUTOMATION_SCRIPTS)
    install(DIRECTORY
        "${CMAKE_CURRENT_SOURCE_DIR}/../scripts/official"
        DESTINATION "${LABELQT_INSTALL_APPDATADIR}/scripts"
        USE_SOURCE_PERMISSIONS
        PATTERN "test" EXCLUDE
        PATTERN "__pycache__" EXCLUDE
        PATTERN "*.pyc" EXCLUDE
        PATTERN "*.pyo" EXCLUDE
        PATTERN "config.json" EXCLUDE
    )
endif()
