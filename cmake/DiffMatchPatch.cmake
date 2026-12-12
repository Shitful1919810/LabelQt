function(labelqt_replace_dmp_region begin_marker end_marker)
    string(FIND "${dmp_source}" "${begin_marker}" first)
    string(FIND "${dmp_source}" "${end_marker}" last)
    if(first LESS 0 OR last LESS_EQUAL first)
        message(FATAL_ERROR "Review Qt 6 diff adapter: upstream region changed at ${begin_marker}")
    endif()
    string(SUBSTRING "${dmp_source}" 0 ${first} prefix)
    string(SUBSTRING "${dmp_source}" ${last} -1 suffix)
    set(dmp_source "${prefix}${suffix}" PARENT_SCOPE)
endfunction()

function(labelqt_add_diff_match_patch target_name)
    set(dmp_source_dir "${CMAKE_CURRENT_SOURCE_DIR}/third_party/diff-match-patch/cpp")
    set(dmp_generated_dir "${CMAKE_CURRENT_BINARY_DIR}/generated/diff-match-patch-qt6")
    file(MAKE_DIRECTORY "${dmp_generated_dir}")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
        "${dmp_source_dir}/diff_match_patch.h" "${dmp_source_dir}/diff_match_patch.cpp")

    # The upstream Qt/C++ port targets Qt 4 era APIs. Keep the submodule pristine and generate a
    # small Qt 6 compatible copy in the build tree instead of patching third-party files in place.
    file(READ "${dmp_source_dir}/diff_match_patch.h" dmp_header)
    # The includes in the upstream header are inside a commented-out example.
    string(PREPEND dmp_header "#pragma once\n#include <QRegularExpression>\n#include <QVariant>\n#include <ctime>\n")
    string(REPLACE
        "static QRegExp BLANKLINEEND;"
        "static QRegularExpression BLANKLINEEND;"
        dmp_header
        "${dmp_header}"
    )
    string(REPLACE
        "static QRegExp BLANKLINESTART;"
        "static QRegularExpression BLANKLINESTART;"
        dmp_header
        "${dmp_header}"
    )
    file(WRITE "${dmp_generated_dir}/diff_match_patch.h" "${dmp_header}")

    file(READ "${dmp_source_dir}/diff_match_patch.cpp" dmp_source)
    # Qt 6 QList invalidates element pointers on insert/remove. Supply index-based
    # implementations in one translation unit, leaving the pinned submodule intact.
    labelqt_replace_dmp_region("void diff_match_patch::diff_cleanupSemantic(" "int diff_match_patch::diff_cleanupSemanticScore(")
    labelqt_replace_dmp_region("void diff_match_patch::diff_cleanupMerge(" "int diff_match_patch::diff_xIndex(")
    string(REPLACE
        "prettyText.replace('\\n', L'\\u00b6');"
        "prettyText.replace(QChar('\\n'), QChar(0x00b6));"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "#include <QtCore>\n#include <time.h>"
        "#include <QtCore>\n#ifdef DELETE\n#undef DELETE\n#endif\n#include <time.h>"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "BLANKLINEEND.indexIn(one) != -1"
        "BLANKLINEEND.match(one).hasMatch()"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "BLANKLINESTART.indexIn(two) != -1"
        "BLANKLINESTART.match(two).hasMatch()"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "QRegExp diff_match_patch::BLANKLINEEND = QRegExp(\"\\\\n\\\\r?\\\\n$\");"
        "QRegularExpression diff_match_patch::BLANKLINEEND(QStringLiteral(\"\\\\n\\\\r?\\\\n$\"));"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "QRegExp diff_match_patch::BLANKLINESTART = QRegExp(\"^\\\\r?\\\\n\\\\r?\\\\n\");"
        "QRegularExpression diff_match_patch::BLANKLINESTART(QStringLiteral(\"^\\\\r?\\\\n\\\\r?\\\\n\"));"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE ".toAscii()" ".toLatin1()" dmp_source "${dmp_source}")
    string(REPLACE
        "std::min(loc, text.length())"
        "std::min(loc, static_cast<int>(text.length()))"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "std::min(loc + bin_mid, text.length())"
        "std::min(loc + bin_mid, static_cast<int>(text.length()))"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "std::min(text.length(), patch.start2 + patch.length1 + padding)"
        "std::min(static_cast<int>(text.length()), patch.start2 + patch.length1 + padding)"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "std::min(diff_text.length(),\n              patch_size - patch.length1 - Patch_Margin)"
        "std::min(static_cast<int>(diff_text.length()),\n              patch_size - patch.length1 - Patch_Margin)"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE "QString::SkipEmptyParts" "Qt::SkipEmptyParts" dmp_source "${dmp_source}")
    string(REPLACE
        "QRegExp patchHeader(\"^@@ -(\\\\d+),?(\\\\d*) \\\\+(\\\\d+),?(\\\\d*) @@$\");"
        "QRegularExpression patchHeader(QStringLiteral(\"^@@ -(\\\\d+),?(\\\\d*) \\\\+(\\\\d+),?(\\\\d*) @@$\"));"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE
        "if (!patchHeader.exactMatch(text.front())) {"
        "const QRegularExpressionMatch patchHeaderMatch = patchHeader.match(text.front());\n    if (!patchHeaderMatch.hasMatch()) {"
        dmp_source
        "${dmp_source}"
    )
    string(REPLACE "patchHeader.cap(" "patchHeaderMatch.captured(" dmp_source "${dmp_source}")
    file(WRITE "${dmp_generated_dir}/diff_match_patch.cpp" "${dmp_source}")

    add_library(${target_name} STATIC
        "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/DiffMatchPatchCleanup.cpp"
        "${dmp_generated_dir}/diff_match_patch.cpp"
        "${dmp_generated_dir}/diff_match_patch.h"
    )
    target_include_directories(${target_name}
        PUBLIC
            "${dmp_generated_dir}"
    )
    target_link_libraries(${target_name} PUBLIC Qt6::Core)
    set_target_properties(${target_name} PROPERTIES
        ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/lib/$<CONFIG>"
        POSITION_INDEPENDENT_CODE ON
    )
endfunction()
