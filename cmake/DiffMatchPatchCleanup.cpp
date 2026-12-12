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
// Modified for LabelQt: Qt 6 QList edits by index, with iterative normalization.
#ifdef DELETE
#undef DELETE
#endif
#include "diff_match_patch.h"

#include <algorithm>
#include <utility>

namespace {
struct EditLengths {
    qsizetype inserted = 0;
    qsizetype deleted = 0;
    qsizetype longest() const
    {
        return std::max(inserted, deleted);
    }
};

bool eliminateSmallEqualities(QList<Diff>& diffs)
{
    QList<qsizetype> equalities;
    EditLengths before, after;
    bool changed = false;
    for (qsizetype i = 0; i < diffs.size(); ++i) {
        if (diffs[i].operation == EQUAL) {
            equalities.append(i);
            before = std::exchange(after, EditLengths{});
            continue;
        }
        (diffs[i].operation == INSERT ? after.inserted : after.deleted) += diffs[i].text.size();
        if (equalities.isEmpty())
            continue;
        const auto index = equalities.last();
        const QString text = diffs[index].text;
        if (text.size() > std::min(before.longest(), after.longest()))
            continue;

        diffs[index].operation = DELETE;
        diffs.insert(index + 1, Diff(INSERT, text));
        changed = true;
        // Re-evaluate the preceding equality with the new, longer edit.
        equalities.removeLast();
        if (!equalities.isEmpty())
            equalities.removeLast();
        i = equalities.isEmpty() ? -1 : equalities.last();
        before = after = {};
    }
    return changed;
}

bool slideEdits(QList<Diff>& diffs)
{
    bool changed = false;
    for (qsizetype i = 1; i + 1 < diffs.size(); ++i) {
        if (diffs[i - 1].operation != EQUAL || diffs[i + 1].operation != EQUAL)
            continue;
        const QString left = diffs[i - 1].text, right = diffs[i + 1].text, edit = diffs[i].text;
        if (edit.endsWith(left)) {
            diffs[i].text = left + edit.chopped(left.size());
            diffs[i + 1].text = left + right;
            diffs.removeAt(i - 1);
        }
        else if (edit.startsWith(right)) {
            diffs[i - 1].text += right;
            diffs[i].text = edit.mid(right.size()) + right;
            diffs.removeAt(i + 1);
        }
        else
            continue;
        changed = true;
    }
    return changed;
}
} // namespace

void diff_match_patch::diff_cleanupMerge(QList<Diff>& diffs)
{
    do {
        QList<Diff> merged;
        auto append = [&](Operation op, const QString& text) {
            if (text.isEmpty())
                return;
            if (!merged.isEmpty() && merged.last().operation == op)
                merged.last().text += text;
            else
                merged.append(Diff(op, text));
        };
        QString removed, added;
        auto flush = [&] {
            if (!removed.isEmpty() && !added.isEmpty()) {
                const int prefix = diff_commonPrefix(removed, added);
                append(EQUAL, removed.left(prefix));
                removed.remove(0, prefix);
                added.remove(0, prefix);
            }
            const int suffix = diff_commonSuffix(removed, added);
            append(DELETE, removed.chopped(suffix));
            append(INSERT, added.chopped(suffix));
            append(EQUAL, removed.right(suffix));
            removed.clear();
            added.clear();
        };
        for (const Diff& part : std::as_const(diffs)) {
            if (part.operation == EQUAL) {
                flush();
                append(EQUAL, part.text);
            }
            else {
                (part.operation == INSERT ? added : removed) += part.text;
            }
        }
        flush();
        diffs.swap(merged);
    } while (slideEdits(diffs));
}

void diff_match_patch::diff_cleanupSemanticLossless(QList<Diff>& diffs)
{
    for (qsizetype i = 1; i + 1 < diffs.size(); ++i) {
        if (diffs[i - 1].operation != EQUAL || diffs[i + 1].operation != EQUAL)
            continue;
        QString left = diffs[i - 1].text, edit = diffs[i].text, right = diffs[i + 1].text;
        const int offset = diff_commonSuffix(left, edit);
        const QString common = edit.right(offset);
        left.chop(offset);
        edit = common + edit.chopped(offset);
        right.prepend(common);

        // Start at the leftmost alignment; prefer the last equally good boundary.
        int best = -1;
        while (true) {
            const int score = diff_cleanupSemanticScore(left, edit) + diff_cleanupSemanticScore(edit, right);
            if (score >= best) {
                best = score;
                diffs[i - 1].text = left;
                diffs[i].text = edit;
                diffs[i + 1].text = right;
            }
            if (edit.isEmpty() || right.isEmpty() || edit.front() != right.front())
                break;
            left += edit.front();
            edit = edit.mid(1) + right.front();
            right.remove(0, 1);
        }
        if (diffs[i + 1].text.isEmpty())
            diffs.removeAt(i + 1);
        if (diffs[i - 1].text.isEmpty()) {
            diffs.removeAt(i - 1);
            --i;
        }
    }
}

void diff_match_patch::diff_cleanupSemantic(QList<Diff>& diffs)
{
    if (eliminateSmallEqualities(diffs))
        diff_cleanupMerge(diffs);
    diff_cleanupSemanticLossless(diffs);
    for (qsizetype i = 1; i < diffs.size(); ++i) {
        if (diffs[i - 1].operation != DELETE || diffs[i].operation != INSERT)
            continue;
        const QString removed = diffs[i - 1].text, added = diffs[i].text;
        const int forward = diff_commonOverlap(removed, added);
        const int reverse = diff_commonOverlap(added, removed);
        const int overlap = std::max(forward, reverse);
        if (!overlap || overlap < std::min(removed.size(), added.size()) / 2.0)
            continue;
        if (reverse > forward)
            std::swap(diffs[i - 1], diffs[i]);
        const Diff common(EQUAL, diffs[i].text.left(overlap));
        diffs[i - 1].text.chop(overlap);
        diffs[i].text.remove(0, overlap);
        diffs.insert(i, common);
        ++i;
    }
}
