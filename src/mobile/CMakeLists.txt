find_package(Qt6 ${LABELQT_MIN_QT_VERSION} REQUIRED COMPONENTS Quick QuickControls2 Svg)
qt_policy(SET QTP0001 NEW)
qt_policy(SET QTP0002 NEW)

if(ANDROID)
    enable_language(C)
    include(FetchContent)
    set(BUILD_SHARED_LIBS OFF)
    set(BUILD_TESTING OFF)
    foreach(tool IN ITEMS XZ XZDEC LZMADEC LZMAINFO SCRIPTS SYMLINKS SYMLINKS_LZMA)
        set(XZ_TOOL_${tool} OFF CACHE BOOL "Only build the liblzma dependency" FORCE)
    endforeach()
    set(XZ_NLS OFF CACHE BOOL "No command-line translations" FORCE)
    set(XZ_DOC OFF CACHE BOOL "No command-line documentation" FORCE)
    FetchContent_Declare(labelqt_xz
        URL https://github.com/tukaani-project/xz/releases/download/v5.8.4/xz-5.8.4.tar.xz
        URL_HASH SHA256=4ce24038fd4221e0d13bc1a2de7a4db56e90b92b3bf75321f6c14be73f65de4b
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(labelqt_xz)
    set_target_properties(liblzma PROPERTIES POSITION_INDEPENDENT_CODE ON)
    # Android ships zlib; liblzma adds LZMA/LZMA2 decoding for ordinary 7z files.
    foreach(feature IN ITEMS WERROR OPENSSL MD LIBB2 LZ4 LZO ZSTD BZip2 LIBXML2
            BSDXML EXPAT WIN32_XMLLITE PCREPOSIX PCRE2POSIX CNG TAR CPIO CAT UNZIP
            XATTR ACL ICONV TEST INSTALL)
        set(ENABLE_${feature} OFF CACHE BOOL "libarchive mobile configuration" FORCE)
    endforeach()
    set(ENABLE_ZLIB ON CACHE BOOL "ZIP compression" FORCE)
    set(ENABLE_LZMA ON CACHE BOOL "7z decompression" FORCE)
    FetchContent_Declare(labelqt_archive
        URL https://github.com/libarchive/libarchive/releases/download/v3.8.11/libarchive-3.8.11.tar.xz
        URL_HASH SHA256=a3dc0872b1b39da34dc18ef1b944f0f11ffd37425d70ae04be679279f1cf43d2
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    # libarchive resets CMAKE_MODULE_PATH; use a scoped config package instead.
    set(_labelqt_prefer_config "${CMAKE_FIND_PACKAGE_PREFER_CONFIG}")
    set(CMAKE_FIND_PACKAGE_PREFER_CONFIG TRUE)
    set(LibLZMA_DIR "${PROJECT_SOURCE_DIR}/cmake/android")
    FetchContent_MakeAvailable(labelqt_archive)
    set(CMAKE_FIND_PACKAGE_PREFER_CONFIG "${_labelqt_prefer_config}")
    set_target_properties(archive_static PROPERTIES POSITION_INDEPENDENT_CODE ON)
    labelqt_add_archive(archive_static)
    target_include_directories(LabelQtArchive PRIVATE "${labelqt_archive_SOURCE_DIR}/libarchive")
endif()

add_library(LabelQtTransfer STATIC
    ../services/transfer/ProjectTransferService.cpp
    ../services/transfer/ReviewPackStore.cpp
    ../services/transfer/WorkspaceStorageService.cpp
    ../services/transfer/ProofreadReportShareService.cpp
    ../services/transfer/ProofreadReportShareService.h
)
target_link_libraries(LabelQtTransfer PUBLIC LabelQtArchive)
set_target_properties(LabelQtTransfer PROPERTIES POSITION_INDEPENDENT_CODE ON)
labelqt_enable_warnings(LabelQtTransfer)

add_library(LabelQtMobilePresentation STATIC
    MobileDocument.cpp MobileDocument.h
    MobileImageReview.cpp MobileImageReview.h
    MobileSearchController.cpp MobileSearchController.h
    MobileLabelModel.cpp MobileLabelModel.h
    MobileWorkspaceController.cpp MobileWorkspaceController.h
    MobileWorkspaceModel.cpp MobileWorkspaceModel.h
    MobileReviewController.cpp MobileReviewController.h
)
target_link_libraries(LabelQtMobilePresentation PUBLIC LabelQtTransfer Qt6::Concurrent)
set_target_properties(LabelQtMobilePresentation PROPERTIES POSITION_INDEPENDENT_CODE ON)
labelqt_enable_warnings(LabelQtMobilePresentation)

qt_add_executable(LabelQtMobile
    main.cpp
    ../platform/android/AndroidFileBridge.cpp
    ../platform/android/AndroidFileBridge.h
)
target_link_libraries(LabelQtMobile PRIVATE LabelQtMobilePresentation Qt6::Quick Qt6::QuickControls2 Qt6::Svg)
labelqt_enable_warnings(LabelQtMobile)
set(LABELQT_MOBILE_VERSION "${LABELQT_VERSION}")
target_compile_definitions(LabelQtMobile PRIVATE LABELQT_MOBILE_VERSION="${LABELQT_MOBILE_VERSION}")
set_source_files_properties(qml/Main.qml PROPERTIES QT_RESOURCE_ALIAS Main.qml)
set_source_files_properties(qml/ProjectCanvas.qml PROPERTIES QT_RESOURCE_ALIAS ProjectCanvas.qml)
set_source_files_properties(qml/IncomingFileDialog.qml PROPERTIES QT_RESOURCE_ALIAS IncomingFileDialog.qml)
set_source_files_properties(qml/ReviewIntakeSheet.qml PROPERTIES QT_RESOURCE_ALIAS ReviewIntakeSheet.qml)
set_source_files_properties(qml/ReviewSources.qml PROPERTIES QT_RESOURCE_ALIAS ReviewSources.qml)
set_source_files_properties(qml/ReviewPairing.qml PROPERTIES QT_RESOURCE_ALIAS ReviewPairing.qml)
set_source_files_properties(qml/PairPageTile.qml PROPERTIES QT_RESOURCE_ALIAS PairPageTile.qml)
set_source_files_properties(qml/PairingPicker.qml PROPERTIES QT_RESOURCE_ALIAS PairingPicker.qml)
set_source_files_properties(qml/ReviewReportSheet.qml PROPERTIES QT_RESOURCE_ALIAS ReviewReportSheet.qml)
set_source_files_properties(qml/ReviewIssues.qml PROPERTIES QT_RESOURCE_ALIAS ReviewIssues.qml)
set_source_files_properties(qml/PageListDialog.qml PROPERTIES QT_RESOURCE_ALIAS PageListDialog.qml)
set_source_files_properties(qml/ReviewPageList.qml PROPERTIES QT_RESOURCE_ALIAS ReviewPageList.qml)
set_source_files_properties(qml/ReviewActionBar.qml PROPERTIES QT_RESOURCE_ALIAS ReviewActionBar.qml)
set_source_files_properties(qml/ImageReviewPage.qml PROPERTIES QT_RESOURCE_ALIAS ImageReviewPage.qml)
set_source_files_properties(qml/PrimaryButton.qml PROPERTIES QT_RESOURCE_ALIAS PrimaryButton.qml)
set_source_files_properties(qml/IconButton.qml PROPERTIES QT_RESOURCE_ALIAS IconButton.qml)
set_source_files_properties(qml/SubmitDialog.qml PROPERTIES QT_RESOURCE_ALIAS SubmitDialog.qml)
set_source_files_properties(qml/ScrollDialog.qml PROPERTIES QT_RESOURCE_ALIAS ScrollDialog.qml)
set_source_files_properties(qml/AboutDialog.qml PROPERTIES QT_RESOURCE_ALIAS AboutDialog.qml)
set_source_files_properties(qml/InspectionPanel.qml PROPERTIES QT_RESOURCE_ALIAS InspectionPanel.qml)
set_source_files_properties(qml/ReviewNotesPanel.qml PROPERTIES QT_RESOURCE_ALIAS ReviewNotesPanel.qml)
set_source_files_properties(qml/ReviewNoteDialog.qml PROPERTIES QT_RESOURCE_ALIAS ReviewNoteDialog.qml)
set_source_files_properties(qml/WorkspaceBrowser.qml PROPERTIES QT_RESOURCE_ALIAS WorkspaceBrowser.qml)
set_source_files_properties(qml/WorkspaceNavigation.qml PROPERTIES QT_RESOURCE_ALIAS WorkspaceNavigation.qml)
set_source_files_properties(qml/LabelEditor.qml PROPERTIES QT_RESOURCE_ALIAS LabelEditor.qml)
set_source_files_properties(qml/LabelList.qml PROPERTIES QT_RESOURCE_ALIAS LabelList.qml)
labelqt_add_icons(LabelQtMobilePresentation)
qt_add_qml_module(LabelQtMobile
    URI LabelQt.Mobile VERSION 1.0
    QML_FILES qml/Main.qml qml/ProjectCanvas.qml qml/IconButton.qml qml/PrimaryButton.qml qml/SubmitDialog.qml qml/WorkspaceBrowser.qml
        qml/ImageReviewPage.qml qml/PageListDialog.qml qml/ReviewPageList.qml qml/ReviewIssues.qml qml/ReviewReportSheet.qml qml/ReviewActionBar.qml
        qml/WorkspaceNavigation.qml qml/LabelList.qml qml/LabelEditor.qml
        qml/IncomingFileDialog.qml
        qml/ReviewIntakeSheet.qml qml/ReviewSources.qml
        qml/ReviewPairing.qml qml/PairPageTile.qml qml/PairingPicker.qml
        qml/ScrollDialog.qml qml/AboutDialog.qml qml/InspectionPanel.qml qml/ReviewNotesPanel.qml qml/ReviewNoteDialog.qml
)
if(Qt6LinguistTools_FOUND)
    qt_add_translations(LabelQtMobile SOURCES ${LABELQT_TRANSLATION_SOURCES}
        TS_FILES ${LABELQT_TRANSLATION_FILES} RESOURCE_PREFIX /i18n)
endif()
if(ANDROID)
    # Stage the Android template and shared license texts outside the source tree.
    set(package_dir "${CMAKE_CURRENT_BINARY_DIR}/android-package")
    file(GLOB_RECURSE android_files CONFIGURE_DEPENDS RELATIVE "${PROJECT_SOURCE_DIR}/android"
        "${PROJECT_SOURCE_DIR}/android/*")
    foreach(file IN LISTS android_files)
        configure_file("${PROJECT_SOURCE_DIR}/android/${file}" "${package_dir}/${file}" COPYONLY)
    endforeach()
    foreach(notice IN LISTS LABELQT_QT_NOTICES)
        get_filename_component(name "${notice}" NAME)
        configure_file("${notice}" "${package_dir}/assets/licenses/Qt/${name}" COPYONLY)
    endforeach()
    set_target_properties(LabelQtMobile PROPERTIES
        QT_ANDROID_PACKAGE_SOURCE_DIR "${package_dir}"
        QT_ANDROID_PACKAGE_NAME org.labelqt.mobile
        QT_ANDROID_VERSION_NAME "${LABELQT_MOBILE_VERSION}"
        QT_ANDROID_VERSION_CODE ${LABELQT_ANDROID_CODE}
        QT_ANDROID_MIN_SDK_VERSION 28
        QT_ANDROID_TARGET_SDK_VERSION 36
    )
endif()
