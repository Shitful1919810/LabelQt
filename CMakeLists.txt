cmake_minimum_required(VERSION 3.24)

set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/version.json")
file(READ "${CMAKE_CURRENT_SOURCE_DIR}/version.json" LABELQT_VERSION_JSON)
string(JSON LABELQT_VERSION GET "${LABELQT_VERSION_JSON}" version)
string(JSON LABELQT_ANDROID_CODE GET "${LABELQT_VERSION_JSON}" androidVersionCode)
if(NOT LABELQT_VERSION MATCHES "^([0-9]+[.][0-9]+[.][0-9]+)(-(alpha|beta|rc)[.][0-9]+)?$")
    message(FATAL_ERROR "Invalid version.json version")
endif()
set(LABELQT_BASE_VERSION "${CMAKE_MATCH_1}")
set(LABELQT_VERSION_SUFFIX "${CMAKE_MATCH_2}")
string(REGEX REPLACE "^-" "" LABELQT_PRERELEASE "${LABELQT_VERSION_SUFFIX}")

project(LabelQt
    VERSION ${LABELQT_BASE_VERSION}
    DESCRIPTION "Cross-platform image labeling and translation assistant"
    HOMEPAGE_URL "https://github.com/Shitful1919810/LabelQt"
    LANGUAGES CXX
)

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON CACHE BOOL "Generate compile_commands.json for clangd")

if(ANDROID)
    set(LABELQT_DESKTOP_DEFAULT OFF)
    set(LABELQT_MOBILE_DEFAULT ON)
else()
    set(LABELQT_DESKTOP_DEFAULT ON)
    set(LABELQT_MOBILE_DEFAULT OFF)
endif()
option(LABELQT_BUILD_DESKTOP "Build the Qt Widgets desktop frontend" ${LABELQT_DESKTOP_DEFAULT})
option(LABELQT_BUILD_MOBILE "Build the Qt Quick mobile frontend" ${LABELQT_MOBILE_DEFAULT})
option(LABELQT_DESKTOP_ARCHIVES "Enable desktop image review archives when libarchive is available" ON)
option(LABELQT_ENABLE_TESTS "Build tests" ON)
option(LABELQT_REQUIRE_LINGUIST_TOOLS "Fail configure when Qt LinguistTools is unavailable" OFF)
option(LABELQT_ENABLE_WINDOWS_STATIC_RELEASE
    "Build the official Windows release target against a fully static Qt dependency set."
    OFF
)
option(LABELQT_ENABLE_DEB_PACKAGE
    "Include the DEB generator in the default CPack generator list."
    OFF
)
option(LABELQT_INSTALL_OFFICIAL_AUTOMATION_SCRIPTS
    "Install the bundled official automation scripts in native packages."
    ON
)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")

include(Dependencies)
include(DiffMatchPatch)
include(ProjectWarnings)
include(GNUInstallDirs)

if(UNIX AND NOT APPLE AND NOT ANDROID AND LABELQT_BUILD_DESKTOP)
    include(CheckPIESupported)
    check_pie_supported()
endif()

labelqt_add_diff_match_patch(DiffMatchPatch)

if(LABELQT_ENABLE_WINDOWS_STATIC_RELEASE)
    if(NOT WIN32)
        message(FATAL_ERROR "LABELQT_ENABLE_WINDOWS_STATIC_RELEASE is only supported on Windows.")
    endif()
    if(QT6_IS_SHARED_LIBS_BUILD)
        message(FATAL_ERROR
            "LABELQT_ENABLE_WINDOWS_STATIC_RELEASE requires a static Qt build. Install or build static Qt and point "
            "CMAKE_PREFIX_PATH/Qt6_DIR to it before configuring a Windows static release preset."
        )
    endif()
    if(MSVC)
        set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")
        set_target_properties(DiffMatchPatch PROPERTIES
            MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>"
        )
    endif()
endif()

if(LABELQT_BUILD_DESKTOP)
    if(NOT EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/third_party/qlementine/CMakeLists.txt")
        message(FATAL_ERROR "Missing Qlementine. Run git submodule update --init --recursive.")
    endif()
    # Keep upstream build options local. Only link the static style, not its plugin or demos.
    function(labelqt_add_qlementine)
        set(BUILD_SHARED_LIBS OFF)
        add_subdirectory(third_party/qlementine EXCLUDE_FROM_ALL)
        set_target_properties(qlementine PROPERTIES POSITION_INDEPENDENT_CODE ON)
        target_compile_options(qlementine PRIVATE
            $<$<CXX_COMPILER_ID:MSVC>:/WX->
            $<$<NOT:$<CXX_COMPILER_ID:MSVC>>:-Wno-error>
        )
    endfunction()
    labelqt_add_qlementine()
endif()

add_subdirectory(src)

if(LABELQT_ENABLE_TESTS)
    enable_testing()
    add_subdirectory(tests)
endif()

if(CMAKE_EXPORT_COMPILE_COMMANDS AND CMAKE_GENERATOR MATCHES "Ninja|Makefiles")
    add_custom_target(LabelQtCompileCommands ALL
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
            "${CMAKE_BINARY_DIR}/compile_commands.json"
            "${CMAKE_SOURCE_DIR}/compile_commands.json"
        COMMENT "Copying compile_commands.json for clangd"
        VERBATIM
    )
endif()

include(Packaging)
