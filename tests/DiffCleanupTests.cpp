/*
 * Diff Match and Patch
 * Copyright 2018 The diff-match-patch Authors.
 * https://github.com/google/diff-match-patch
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *   http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */
// Upstream cleanup vectors adapted to Qt Test, plus LabelQt regressions.
#include <QtTest>
#ifdef DELETE
#undef DELETE
#endif
#include "diff_match_patch.h"
#include "services/proofread/TextDiffService.h"

class DiffCleanupTests : public QObject {
    Q_OBJECT
    diff_match_patch dmp;
    template <class... Parts>
    static QList<Diff> diffList(Parts... parts)
    {
        return {parts...};
    }

private slots:

    void testDiffCleanupMerge()
    {
        // Cleanup a messy diff.
        QList<Diff> diffs;
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(), "diff_cleanupMerge: Null case.");

        diffs = diffList(Diff(EQUAL, "a"), Diff(DELETE, "b"), Diff(INSERT, "c"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "a"), Diff(DELETE, "b"), Diff(INSERT, "c")),
                 "diff_cleanupMerge: No change case.");

        diffs = diffList(Diff(EQUAL, "a"), Diff(EQUAL, "b"), Diff(EQUAL, "c"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "abc")), "diff_cleanupMerge: Merge equalities.");

        diffs = diffList(Diff(DELETE, "a"), Diff(DELETE, "b"), Diff(DELETE, "c"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abc")), "diff_cleanupMerge: Merge deletions.");

        diffs = diffList(Diff(INSERT, "a"), Diff(INSERT, "b"), Diff(INSERT, "c"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(INSERT, "abc")), "diff_cleanupMerge: Merge insertions.");

        diffs = diffList(Diff(DELETE, "a"), Diff(INSERT, "b"), Diff(DELETE, "c"), Diff(INSERT, "d"), Diff(EQUAL, "e"),
                         Diff(EQUAL, "f"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "ac"), Diff(INSERT, "bd"), Diff(EQUAL, "ef")),
                 "diff_cleanupMerge: Merge interweave.");

        diffs = diffList(Diff(DELETE, "a"), Diff(INSERT, "abc"), Diff(DELETE, "dc"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "a"), Diff(DELETE, "d"), Diff(INSERT, "b"), Diff(EQUAL, "c")),
                 "diff_cleanupMerge: Prefix and suffix detection.");

        diffs =
            diffList(Diff(EQUAL, "x"), Diff(DELETE, "a"), Diff(INSERT, "abc"), Diff(DELETE, "dc"), Diff(EQUAL, "y"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "xa"), Diff(DELETE, "d"), Diff(INSERT, "b"), Diff(EQUAL, "cy")),
                 "diff_cleanupMerge: Prefix and suffix detection with equalities.");

        diffs = diffList(Diff(EQUAL, "a"), Diff(INSERT, "ba"), Diff(EQUAL, "c"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(INSERT, "ab"), Diff(EQUAL, "ac")), "diff_cleanupMerge: Slide edit left.");

        diffs = diffList(Diff(EQUAL, "c"), Diff(INSERT, "ab"), Diff(EQUAL, "a"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "ca"), Diff(INSERT, "ba")), "diff_cleanupMerge: Slide edit right.");

        diffs = diffList(Diff(EQUAL, "a"), Diff(DELETE, "b"), Diff(EQUAL, "c"), Diff(DELETE, "ac"), Diff(EQUAL, "x"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abc"), Diff(EQUAL, "acx")),
                 "diff_cleanupMerge: Slide edit left recursive.");

        diffs = diffList(Diff(EQUAL, "x"), Diff(DELETE, "ca"), Diff(EQUAL, "c"), Diff(DELETE, "b"), Diff(EQUAL, "a"));
        dmp.diff_cleanupMerge(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "xca"), Diff(DELETE, "cba")),
                 "diff_cleanupMerge: Slide edit right recursive.");
    }

    void testDiffCleanupSemanticLossless()
    {
        // Slide diffs to match logical boundaries.
        QList<Diff> diffs = diffList();
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(), "diff_cleanupSemantic: Null case.");

        diffs = diffList(Diff(EQUAL, "AAA\r\n\r\nBBB"), Diff(INSERT, "\r\nDDD\r\n\r\nBBB"), Diff(EQUAL, "\r\nEEE"));
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "AAA\r\n\r\n"), Diff(INSERT, "BBB\r\nDDD\r\n\r\n"),
                                   Diff(EQUAL, "BBB\r\nEEE")),
                 "diff_cleanupSemanticLossless: Blank lines.");

        diffs = diffList(Diff(EQUAL, "AAA\r\nBBB"), Diff(INSERT, " DDD\r\nBBB"), Diff(EQUAL, " EEE"));
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "AAA\r\n"), Diff(INSERT, "BBB DDD\r\n"), Diff(EQUAL, "BBB EEE")),
                 "diff_cleanupSemanticLossless: Line boundaries.");

        diffs = diffList(Diff(EQUAL, "The c"), Diff(INSERT, "ow and the c"), Diff(EQUAL, "at."));
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "The "), Diff(INSERT, "cow and the "), Diff(EQUAL, "cat.")),
                 "diff_cleanupSemantic: Word boundaries.");

        diffs = diffList(Diff(EQUAL, "The-c"), Diff(INSERT, "ow-and-the-c"), Diff(EQUAL, "at."));
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "The-"), Diff(INSERT, "cow-and-the-"), Diff(EQUAL, "cat.")),
                 "diff_cleanupSemantic: Alphanumeric boundaries.");

        diffs = diffList(Diff(EQUAL, "a"), Diff(DELETE, "a"), Diff(EQUAL, "ax"));
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "a"), Diff(EQUAL, "aax")), "diff_cleanupSemantic: Hitting the start.");

        diffs = diffList(Diff(EQUAL, "xa"), Diff(DELETE, "a"), Diff(EQUAL, "a"));
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "xaa"), Diff(DELETE, "a")), "diff_cleanupSemantic: Hitting the end.");

        diffs = diffList(Diff(EQUAL, "The xxx. The "), Diff(INSERT, "zzz. The "), Diff(EQUAL, "yyy."));
        dmp.diff_cleanupSemanticLossless(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "The xxx."), Diff(INSERT, " The zzz."), Diff(EQUAL, " The yyy.")),
                 "diff_cleanupSemantic: Sentence boundaries.");
    }

    void testDiffCleanupSemantic()
    {
        // Cleanup semantically trivial equalities.
        QList<Diff> diffs = diffList();
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(), "diff_cleanupSemantic: Null case.");

        diffs = diffList(Diff(DELETE, "ab"), Diff(INSERT, "cd"), Diff(EQUAL, "12"), Diff(DELETE, "e"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "ab"), Diff(INSERT, "cd"), Diff(EQUAL, "12"), Diff(DELETE, "e")),
                 "diff_cleanupSemantic: No elimination #1.");

        diffs = diffList(Diff(DELETE, "abc"), Diff(INSERT, "ABC"), Diff(EQUAL, "1234"), Diff(DELETE, "wxyz"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abc"), Diff(INSERT, "ABC"), Diff(EQUAL, "1234"), Diff(DELETE, "wxyz")),
                 "diff_cleanupSemantic: No elimination #2.");

        diffs = diffList(Diff(DELETE, "a"), Diff(EQUAL, "b"), Diff(DELETE, "c"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abc"), Diff(INSERT, "b")),
                 "diff_cleanupSemantic: Simple elimination.");

        diffs = diffList(Diff(DELETE, "ab"), Diff(EQUAL, "cd"), Diff(DELETE, "e"), Diff(EQUAL, "f"), Diff(INSERT, "g"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abcdef"), Diff(INSERT, "cdfg")),
                 "diff_cleanupSemantic: Backpass elimination.");

        diffs = diffList(Diff(INSERT, "1"), Diff(EQUAL, "A"), Diff(DELETE, "B"), Diff(INSERT, "2"), Diff(EQUAL, "_"),
                         Diff(INSERT, "1"), Diff(EQUAL, "A"), Diff(DELETE, "B"), Diff(INSERT, "2"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "AB_AB"), Diff(INSERT, "1A2_1A2")),
                 "diff_cleanupSemantic: Multiple elimination.");

        diffs = diffList(Diff(EQUAL, "The c"), Diff(DELETE, "ow and the c"), Diff(EQUAL, "at."));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(EQUAL, "The "), Diff(DELETE, "cow and the "), Diff(EQUAL, "cat.")),
                 "diff_cleanupSemantic: Word boundaries.");

        diffs = diffList(Diff(DELETE, "abcxx"), Diff(INSERT, "xxdef"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abcxx"), Diff(INSERT, "xxdef")),
                 "diff_cleanupSemantic: No overlap elimination.");

        diffs = diffList(Diff(DELETE, "abcxxx"), Diff(INSERT, "xxxdef"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abc"), Diff(EQUAL, "xxx"), Diff(INSERT, "def")),
                 "diff_cleanupSemantic: Overlap elimination.");

        diffs = diffList(Diff(DELETE, "xxxabc"), Diff(INSERT, "defxxx"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(INSERT, "def"), Diff(EQUAL, "xxx"), Diff(DELETE, "abc")),
                 "diff_cleanupSemantic: Reverse overlap elimination.");

        diffs = diffList(Diff(DELETE, "abcd1212"), Diff(INSERT, "1212efghi"), Diff(EQUAL, "----"), Diff(DELETE, "A3"),
                         Diff(INSERT, "3BC"));
        dmp.diff_cleanupSemantic(diffs);
        QVERIFY2(diffs == diffList(Diff(DELETE, "abcd"), Diff(EQUAL, "1212"), Diff(INSERT, "efghi"),
                                   Diff(EQUAL, "----"), Diff(DELETE, "A"), Diff(EQUAL, "3"), Diff(INSERT, "BC")),
                 "diff_cleanupSemantic: Two overlap eliminations.");
    }

    void preservesInputs()
    {
        QRandomGenerator generator(42);
        auto sample = [&] {
            QString s = QStringLiteral("");
            const QString alphabet = QStringLiteral("见所顶あいうabc \n");
            for (int n = generator.bounded(64); n > 0; --n)
                s += alphabet.at(generator.bounded(int(alphabet.size())));
            return s;
        };
        for (int i = 0; i < 2000; ++i) {
            const QString a = i ? sample() : QStringLiteral("登顶所见绝美风景的代价是");
            const QString b = i ? sample() : QStringLiteral("登顶见到绝美风景的代价是");
            auto parts = dmp.diff_main(a, b, false);
            dmp.diff_cleanupSemantic(parts);
            QCOMPARE(dmp.diff_text1(parts), a);
            QCOMPARE(dmp.diff_text2(parts), b);
        }
    }
    void validUnicode()
    {
        const auto parts =
            labelqt::services::TextDiffService::diff(QStringLiteral("a\U0001F600b"), QStringLiteral("a\U0001F601b"));
        QVERIFY(!parts.isEmpty());
        for (const auto& part : parts)
            QVERIFY(part.text.isValidUtf16());
    }
};
QTEST_APPLESS_MAIN(DiffCleanupTests)
#include "DiffCleanupTests.moc"
