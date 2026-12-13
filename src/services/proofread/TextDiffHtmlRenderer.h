#pragma once

#include <QString>

namespace labelqt::services {

class TextDiffHtmlRenderer final {
public:
    struct Columns {
        QString before;
        QString after;
    };
    static Columns renderColumns(const QString& beforeText, const QString& afterText);
    static QString renderInlineDiff(const QString& beforeText, const QString& afterText,
                                    const QString& noTextChangeText, bool showUnchangedText = false);
    static QString escapedText(QString text);
};

} // namespace labelqt::services
