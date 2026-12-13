#include "ImageReviewSession.h"
#include <QDir>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QSet>
#include <QtConcurrentRun>
#include <algorithm>
#include <utility>

namespace labelqt::services {
using core::MatchBasis;
using core::ReviewMapping;

ImageReviewSession::ImageReviewSession(QString storage) : m_storage(std::move(storage)) {}
ImageReviewSession::~ImageReviewSession()
{
    if (m_loadingA)
        m_loadingA->store(true);
    if (m_loadingB)
        m_loadingB->store(true);
}

void ImageReviewSession::cancel()
{
    for (auto* flag : {&m_loadingA, &m_loadingB})
        if (*flag) {
            (*flag)->store(true);
            flag->reset();
        }
    emit stateChanged();
}

void ImageReviewSession::clear()
{
    cancel();
    m_pair.setOriginalPinned(false);
    m_a = {};
    m_b = {};
    m_labelSource = -1;
    m_error.clear();
    rebuild(-1);
    emit labelSourceChanged();
}

void ImageReviewSession::showError(QString error)
{
    m_error = std::move(error);
    emit stateChanged();
}

void ImageReviewSession::load(bool original, Loader loader)
{
    auto& active = original ? m_loadingA : m_loadingB;
    if (active)
        active->store(true);
    const auto flag = std::make_shared<std::atomic_bool>(false);
    active = flag;
    auto* job = new QFutureWatcher<ReviewSource::Result>(this);
    connect(job, &QFutureWatcherBase::finished, this, [this, job, flag, original] {
        job->deleteLater();
        if (flag->load())
            return;
        (original ? m_loadingA : m_loadingB).reset();
        auto source = job->result();
        if (!source)
            showError(source.error());
        else
            setSource(original, std::move(*source));
    });
    job->setFuture(QtConcurrent::run([flag, loader = std::move(loader)]() -> ReviewSource::Result {
        try {
            return loader(flag);
        }
        catch (...) {
            return std::unexpected(tr("Cannot read the image source."));
        }
    }));
    emit stateChanged();
}

void ImageReviewSession::setSource(bool original, ReviewSource source)
{
    auto& active = original ? m_loadingA : m_loadingB;
    if (active) {
        active->store(true);
        active.reset();
    }
    const int initial = original ? source.initial : std::max(0, current().a);
    if (original) {
        m_a = std::move(source);
        m_labelSource = m_a.layers.size() == 1 ? 0 : -1;
    }
    else {
        // Show the newly supplied result. In contrast, page navigation keeps the chosen side.
        m_pair.setOriginalPinned(false);
        source.layers.clear();
        m_b = std::move(source);
    }
    m_error.clear();
    rebuild(initial);
    if (original)
        emit labelSourceChanged();
}

void ImageReviewSession::rebuild(int index)
{
    m_history.clear();
    m_record.reset();
    m_draft.clear();
    m_rows = core::matchReviewPages(m_a.names(), m_b.names());
    if (hasBoth()) {
        // Manually selecting one result against a multi-page project targets its current page.
        if (m_b.singleFile && m_b.pages.size() == 1 && m_rows.last().a < 0)
            m_rows = core::pairReviewPages(m_rows, index, 0);
        m_record.emplace(m_a, m_b);
        if (!m_storage.isEmpty() && QDir().mkpath(m_storage)) {
            m_draft = QDir(m_storage).filePath(m_record->key() + ".labelqt-qc.json");
            if (QFileInfo::exists(m_draft)) {
                if (auto saved = m_record->read(m_draft))
                    m_rows = std::move(*saved);
                else
                    m_error = saved.error();
            }
        }
    }
    apply(m_rows, index);
}

QString ImageReviewSession::describe(const core::ReviewRow& row) const
{
    const auto name = [](const ReviewPage& p) { return p.size.isEmpty() ? QStringLiteral("! ") + p.name : p.name; };
    if (row.a < 0)
        return tr("Missing original: %1").arg(name(m_b.pages.at(row.b)));
    if (row.b < 0)
        return tr("Missing result: %1").arg(name(m_a.pages.at(row.a)));
    const auto basis = row.basis == MatchBasis::Manual ? tr("Manual")
                       : row.basis == MatchBasis::Stem ? tr("Same stem")
                                                       : tr("Same name");
    return QStringLiteral("%1  |  %2  (%3)").arg(name(m_a.pages.at(row.a)), name(m_b.pages.at(row.b)), basis);
}

void ImageReviewSession::apply(ReviewMapping next, int index)
{
    m_rows = std::move(next);
    QList<ReviewPageList::Entry> entries;
    entries.reserve(m_rows.size());
    int matched = 0, bad = 0;
    for (const auto& row : std::as_const(m_rows)) {
        const auto* a = row.a >= 0 ? &m_a.pages.at(row.a) : nullptr;
        const auto* b = row.b >= 0 ? &m_b.pages.at(row.b) : nullptr;
        const bool paired = a && b;
        const int unreadable = int(a && a->size.isEmpty()) + int(b && b->size.isEmpty());
        entries.append({(a ? a : b)->name, describe(row), paired, unreadable > 0});
        matched += paired;
        bad += unreadable;
    }
    m_summary = tr("%1 paired, %2 unpaired, %3 unreadable").arg(matched).arg(m_rows.size() - matched).arg(bad);
    m_index = m_rows.isEmpty() ? -1 : std::clamp(index, 0, static_cast<int>(m_rows.size()) - 1);
    m_pages.replace(std::move(entries));
    emit mappingChanged();
    navigate(m_index);
    emit stateChanged();
}

void ImageReviewSession::navigate(int row)
{
    if (row < 0 && !m_rows.isEmpty())
        return;
    if (row >= m_rows.size())
        return;
    m_index = row;
    m_pair.setImageSizes({}, {}, {});
    updateLabels();
    emit currentChanged();
}

QStringList ImageReviewSession::labelSources() const
{
    QStringList names;
    for (const auto& layer : m_a.layers)
        names.append(layer.name);
    return names;
}

void ImageReviewSession::selectLabelSource(int index)
{
    if (index < 0 || index >= m_a.layers.size())
        return;
    m_labelSource = index;
    updateLabels(true);
    m_pair.setShowLabels(true);
    emit labelSourceChanged();
}

void ImageReviewSession::updateLabels(bool resetFilter)
{
    if (m_labelSource < 0) {
        m_pair.setLabels({}, {});
        return;
    }
    const auto& layer = m_a.layers.at(m_labelSource);
    m_pair.setLabels(layer.pages.value(current().a), layer.groups, resetFilter);
}

const ReviewPage* ImageReviewSession::page(bool original) const
{
    const auto row = current();
    const auto i = original ? row.a : row.b;
    return i < 0 ? nullptr : &(original ? m_a : m_b).pages.at(i);
}
QString ImageReviewSession::originalName() const
{
    return hasOriginal() ? page(true)->name : QString{};
}
QString ImageReviewSession::resultName() const
{
    return hasResult() ? page(false)->name : QString{};
}
QUrl ImageReviewSession::originalSource() const
{
    return hasOriginal() && !page(true)->size.isEmpty() ? QUrl::fromLocalFile(page(true)->path) : QUrl{};
}
QUrl ImageReviewSession::resultSource() const
{
    return hasResult() && !page(false)->size.isEmpty() ? QUrl::fromLocalFile(page(false)->path) : QUrl{};
}
QStringList ImageReviewSession::candidates() const
{
    return choosingOriginal() ? m_a.names() : m_b.names();
}
int ImageReviewSession::candidate() const
{
    return choosingOriginal() ? -1 : current().b;
}

const ReviewPage* ImageReviewSession::previewPage(bool original, int candidate) const
{
    if (original != choosingOriginal())
        return page(original);
    const auto& pages = original ? m_a.pages : m_b.pages;
    return candidate >= 0 && candidate < pages.size() ? &pages.at(candidate) : nullptr;
}

QUrl ImageReviewSession::previewSource(bool original, int candidate) const
{
    const auto* p = previewPage(original, candidate);
    return p && !p->size.isEmpty() ? QUrl::fromLocalFile(p->path) : QUrl{};
}

int ImageReviewSession::maximumCount(int candidate) const
{
    if (!hasBoth() || candidate < 0)
        return 1;
    const auto row = current();
    const auto first = choosingOriginal() ? candidate : row.a;
    const auto second = choosingOriginal() ? row.b : candidate;
    return std::max(1, static_cast<int>(std::min(m_a.pages.size() - first, m_b.pages.size() - second)));
}

QString ImageReviewSession::preview(int candidate, int count) const
{
    const auto next = core::pairReviewPages(m_rows, m_index, candidate, count);
    QStringList lines;
    QSet<int> previouslyUnpaired;
    for (const auto& row : m_rows)
        if (row.a < 0)
            previouslyUnpaired.insert(row.b);
    for (const auto& row : next)
        if (row.a >= 0 ? row != m_rows.at(row.a) : !previouslyUnpaired.contains(row.b))
            lines.append(describe(row));
    return lines.join('\n');
}

void ImageReviewSession::edit(ReviewMapping next, int index)
{
    if (next == m_rows || !m_record)
        return;
    const auto before = m_rows;
    m_history.push(
        tr("Pair pages"),
        [this, before, old = m_index] {
            m_rows = before;
            m_index = old;
        },
        [this, next, index] {
            m_rows = next;
            m_index = index;
        });
    apply(std::move(next), index);
}

bool ImageReviewSession::assign(int candidate, int count)
{
    if (loading() || !hasBoth() || candidate < -1 || count < 1)
        return false;
    const auto next = core::pairReviewPages(m_rows, m_index, candidate, count);
    if (next == m_rows)
        return true;
    if (auto result = m_record->save(m_draft, next); !result) {
        showError(result.error());
        return false;
    }
    m_error.clear();
    edit(next, choosingOriginal() ? candidate : m_index);
    return true;
}

void ImageReviewSession::undo()
{
    stepHistory(false);
}
void ImageReviewSession::redo()
{
    stepHistory(true);
}

void ImageReviewSession::stepHistory(bool forward)
{
    if (loading() || !(forward ? canRedo() : canUndo()))
        return;
    const auto oldIndex = m_index;
    forward ? m_history.redo() : m_history.undo();
    if (auto result = m_record->save(m_draft, m_rows); !result) {
        forward ? m_history.undo() : m_history.redo();
        m_index = oldIndex;
        showError(result.error());
        return;
    }
    m_error.clear();
    apply(m_rows, m_index);
}

bool ImageReviewSession::importRecord(const QString& path)
{
    if (!m_record || loading())
        return false;
    auto incoming = *m_record;
    auto rows = incoming.read(path);
    if (!rows) {
        showError(rows.error());
        return false;
    }
    if (auto result = m_record->save(m_draft, *rows); !result) {
        showError(result.error());
        return false;
    }
    m_error.clear();
    edit(*rows, m_index);
    emit stateChanged();
    return true;
}

bool ImageReviewSession::exportRecord(const QString& path)
{
    if (!m_record || loading())
        return false;
    auto output = *m_record;
    auto result = output.save(path, m_rows, true);
    showError(result ? QString{} : result.error());
    return result.has_value();
}
} // namespace labelqt::services
