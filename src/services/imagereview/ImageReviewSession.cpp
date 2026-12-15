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

ImageReviewSession::ImageReviewSession(QString storage) : m_storage(std::move(storage))
{
    connect(&m_pair, &ImageReviewPair::viewportAdjusted, this, [this] { m_pendingView.reset(); });
    connect(&m_pair, &ImageReviewPair::linkChanged, this, &ImageReviewSession::restoreView);
}
ImageReviewSession::~ImageReviewSession()
{
    if (m_loadingA)
        m_loadingA->store(true);
    if (m_loadingB)
        m_loadingB->store(true);
}

void ImageReviewSession::cancel()
{
    m_intake.discard();
    m_restoring.reset();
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
    m_pendingView.reset();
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

void ImageReviewSession::setSideBySide(bool split)
{
    if (m_split == split)
        return;
    m_split = split;
    emit sideBySideChanged();
}

void ImageReviewSession::resetSources()
{
    clear();
    ReviewBookmark::forget(m_storage);
}

void ImageReviewSession::checkpoint()
{
    if (loading() || m_incompleteRestore || m_intake.pending() || m_index < 0 || m_pendingView || m_storage.isEmpty())
        return;
    if ((!m_a.pages.isEmpty() && !m_a.origin.kind) || (!m_b.pages.isEmpty() && !m_b.origin.kind))
        return;
    const auto side = [this](bool original) {
        const auto* view = original ? m_pair.original() : m_pair.result();
        const auto* p = page(original);
        return ReviewBookmark::Side{(original ? m_a : m_b).origin, p ? p->name : QString{},
                                    p && m_pair.hasImage(original) ? p->digest : QByteArray{}, view->center(),
                                    view->zoom()};
    };
    ReviewBookmark bookmark;
    bookmark.context = m_context;
    bookmark.patches = m_b.patches;
    if (m_record)
        bookmark.recordKey = m_record->key();
    bookmark.original = side(true);
    bookmark.result = side(false);
    bookmark.split = m_split;
    bookmark.pinned = m_pair.originalPinned();
    bookmark.linked = m_pair.linked();
    if (m_record && m_b.singleFile) {
        bookmark.singleSourceKey = m_record->key();
        bookmark.singleAnchor = m_b.initial;
    }
    if (!bookmark.write(m_storage))
        showError(tr("Cannot save the image review position."));
}

bool ImageReviewSession::resume(const QString& context, const Resolver& resolve)
{
    clear();
    m_context = context;
    const auto saved = ReviewBookmark::read(m_storage);
    if (!saved || !resolve ||
        (!context.isEmpty() && saved->context != context && saved->original.origin.key() != context))
        return false;
    auto a = saved->original.origin.kind ? resolve(saved->original.origin, true) : Loader{};
    auto b = saved->result.origin.kind ? resolve(saved->result.origin, false) : Loader{};
    if (b && !saved->patches.isEmpty()) {
        QList<QPair<ReviewOrigin, Loader>> layers;
        for (const auto& part : saved->patches) {
            auto loader = resolve(part, false);
            if (!loader) {
                b = {};
                break;
            }
            layers.append({part, std::move(loader)});
        }
        if (b)
            b = [base = std::move(b), layers = std::move(layers)](const auto& stop) -> ReviewSource::Result {
                auto source = base(stop);
                for (const auto& [origin, loader] : layers) {
                    if (!source || stop->load())
                        break;
                    auto patch = loader(stop);
                    if (!patch)
                        return patch;
                    patch->origin = origin;
                    source = ReviewRevision::overlay(*source, *patch);
                }
                return source;
            };
    }
    if (!a && !b)
        return false;
    if (context.isEmpty())
        m_context = saved->context;
    setSideBySide(saved->split);
    m_restoring.emplace();
    m_restoring->bookmark = *saved;
    if ((saved->original.origin.kind && !a) || (saved->result.origin.kind && !b))
        m_restoring->error = tr("Cannot read the image source.");
    if (a)
        startLoad(true, std::move(a), saved->original.origin);
    if (b)
        startLoad(false, std::move(b), saved->result.origin);
    emit stateChanged();
    return true;
}

void ImageReviewSession::load(bool original, Loader loader, ReviewOrigin origin)
{
    if (!loader) {
        showError(tr("Cannot read the image source."));
        return;
    }
    if (m_restoring)
        cancel();
    m_intake.discard();
    m_pendingView.reset();
    startLoad(original, std::move(loader), std::move(origin));
    emit stateChanged();
}

void ImageReviewSession::loadRevision(Loader loader, ReviewOrigin origin)
{
    if (!loader || !m_record || m_intake.pending() || loading() || m_feedback.editing())
        return;
    startLoad(false, std::move(loader), std::move(origin), true);
    emit stateChanged();
}

void ImageReviewSession::startLoad(bool original, Loader loader, ReviewOrigin origin, bool revision)
{
    auto& active = original ? m_loadingA : m_loadingB;
    if (active)
        active->store(true);
    const auto flag = std::make_shared<std::atomic_bool>(false);
    active = flag;
    auto* job = new QFutureWatcher<ReviewSource::Result>(this);
    connect(job, &QFutureWatcherBase::finished, this,
            [this, job, flag, original, revision, origin = std::move(origin)] {
                job->deleteLater();
                if (flag->load())
                    return;
                (original ? m_loadingA : m_loadingB).reset();
                auto source = job->result();
                if (source)
                    source->origin = origin;
                if (revision && source) {
                    m_intake.stage(std::move(*source));
                    emit stateChanged();
                }
                else
                    finishLoad(original, std::move(source));
            });
    job->setFuture(QtConcurrent::run([flag, loader = std::move(loader)]() -> ReviewSource::Result {
        try {
            return loader(flag);
        }
        catch (...) {
            return std::unexpected(tr("Cannot read the image source."));
        }
    }));
}

void ImageReviewSession::finishLoad(bool original, ReviewSource::Result source)
{
    if (!m_restoring) {
        if (source)
            setSource(original, std::move(*source));
        else
            showError(source.error());
        return;
    }
    // Publish the pair together, independent of which worker happened to finish first.
    if (source)
        (original ? m_restoring->a : m_restoring->b) = std::move(*source);
    else
        m_restoring->error = source.error();
    if (loading())
        return;
    auto restored = std::move(*m_restoring);
    m_restoring.reset();
    m_a = std::move(restored.a);
    m_b = std::move(restored.b);
    m_b.layers.clear();
    m_error = std::move(restored.error);
    m_labelSource = m_a.layers.size() == 1 ? 0 : -1;
    m_pair.setOriginalPinned(restored.bookmark.pinned);
    rebuild(m_a.initial, &restored.bookmark);
    emit labelSourceChanged();
}

void ImageReviewSession::restoreView()
{
    if (!m_pendingView)
        return;
    const bool a = m_pendingView->original.matches(page(true));
    const bool b = m_pendingView->result.matches(page(false));
    // Restore both sides together, unless a newer interaction already superseded the bookmark.
    if ((!originalSource().isEmpty() && !m_pair.hasImage(true)) ||
        (!resultSource().isEmpty() && !m_pair.hasImage(false)))
        return;
    const auto saved = std::exchange(m_pendingView, std::nullopt);
    if (!a && !b)
        return;
    m_pair.setLinked(false);
    if (a)
        m_pair.original()->moveTo(saved->original.center, saved->original.zoom);
    if (b)
        m_pair.result()->moveTo(saved->result.center, saved->result.zoom);
    m_pair.setLinked(a && b && saved->linked);
}

void ImageReviewSession::setSource(bool original, ReviewSource source)
{
    if (m_restoring)
        cancel();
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

void ImageReviewSession::rebuild(int index, const ReviewBookmark* bookmark)
{
    m_intake.discard();
    // Closing a partially restored view must not replace the only reference to missing sources.
    m_incompleteRestore = bookmark && ((bookmark->original.origin.kind && m_a.pages.isEmpty()) ||
                                       (bookmark->result.origin.kind && m_b.pages.isEmpty()));
    m_recheckOnly = false;
    m_state = {};
    m_history.clear();
    m_record.reset();
    m_draft.clear();
    m_state.rows = core::matchReviewPages(m_a.names(), m_b.names());
    if (hasBoth()) {
        m_record.emplace(m_a, m_b);
        const auto key = m_record->key();
        // A single, differently named result targets the page where the user picked it.
        if (m_b.singleFile && m_b.pages.size() == 1 && m_state.rows.last().a < 0) {
            m_b.initial = index;
            if (bookmark)
                m_b.initial = bookmark->singleSourceKey == key ? bookmark->singleAnchor : -1;
            if (m_b.initial >= 0 && m_b.initial < m_a.pages.size())
                m_state.rows = core::pairReviewPages(m_state.rows, m_b.initial, 0);
        }
        if (!m_storage.isEmpty() && QDir().mkpath(m_storage)) {
            m_draft = QDir(m_storage).filePath(key + ".labelqt-qc.json");
            if (QFileInfo::exists(m_draft)) {
                if (auto saved = m_record->read(m_draft))
                    m_state = std::move(*saved);
                else
                    m_error = saved.error();
            }
        }
    }
    // Select by image identity, never an old row number after a folder has changed.
    if (bookmark) {
        const bool byOriginal = !bookmark->original.name.isEmpty() && !m_a.pages.isEmpty();
        const auto& pages = byOriginal ? m_a.pages : m_b.pages;
        const auto& name = byOriginal ? bookmark->original.name : bookmark->result.name;
        const auto it = std::ranges::find(pages, name, &ReviewPage::name);
        if (it != pages.end()) {
            const auto target = it - pages.begin();
            const auto row =
                std::ranges::find(m_state.rows, target, byOriginal ? &core::ReviewRow::a : &core::ReviewRow::b);
            if (row != m_state.rows.end())
                index = static_cast<int>(row - m_state.rows.begin());
        }
    }
    publish(index, true);
    if (bookmark && m_record && !bookmark->recordKey.isEmpty() && bookmark->recordKey != m_record->key() &&
        !m_draft.isEmpty() && !QFileInfo::exists(m_draft)) {
        const auto previous = QDir(m_storage).filePath(bookmark->recordKey + ".labelqt-qc.json");
        if (QFileInfo::exists(previous))
            m_intake.open(previous);
    }
    if (bookmark) {
        m_pendingView = *bookmark;
        restoreView();
    }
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

void ImageReviewSession::setRecheckOnly(bool enabled)
{
    if (enabled == m_recheckOnly || (enabled && !recheckCount()) || m_feedback.editing())
        return;
    m_recheckOnly = enabled;
    const auto first = std::ranges::find_if(std::as_const(m_state.rows), [this](const auto& r) {
        return m_state.recheck.contains(core::ReviewState::key(r));
    });
    const int index = enabled && !m_state.recheck.contains(core::ReviewState::key(current()))
                          ? static_cast<int>(first - m_state.rows.cbegin())
                          : m_index;
    publish(index, index != m_index);
}

void ImageReviewSession::publish(int index, bool reload)
{
    QHash<int, int> missing, open;
    int total = 0;
    for (const auto& issue : m_state.issues)
        if (!issue.resolved) {
            if (!issue.detached())
                ++(issue.missing() ? missing : open)[issue.image];
            ++total;
        }
    QList<ReviewPageList::Entry> entries;
    entries.reserve(m_state.rows.size());
    if (!recheckCount())
        m_recheckOnly = false;
    int matched = 0, bad = 0;
    for (int i = 0; i < m_state.rows.size(); ++i) {
        const auto& row = m_state.rows.at(i);
        const bool pending = m_state.recheck.contains(core::ReviewState::key(row));
        const auto* a = row.a >= 0 ? &m_a.pages.at(row.a) : nullptr;
        const auto* b = row.b >= 0 ? &m_b.pages.at(row.b) : nullptr;
        const bool paired = a && b;
        const int unreadable = int(a && a->size.isEmpty()) + int(b && b->size.isEmpty());
        const int count = missing.value(row.a) + open.value(row.b);
        const auto prefix = pending && !m_recheckOnly        ? tr("[Recheck] ")
                            : count                          ? tr("[%1 open] ").arg(count)
                            : m_state.passed.contains(row.a) ? tr("[Passed] ")
                                                             : QString{};
        if (pending || !m_recheckOnly)
            entries.append({prefix + (a ? a : b)->name, prefix + describe(row), paired, unreadable > 0, i});
        matched += paired;
        bad += unreadable;
    }
    m_summary = tr("%1 paired, %2 unpaired, %3 unreadable").arg(matched).arg(m_state.rows.size() - matched).arg(bad);
    if (hasVerdicts())
        m_summary = tr("%1/%2 passed, %3 open").arg(m_state.passed.size()).arg(m_state.rows.size()).arg(total) +
                    QStringLiteral("  |  ") + m_summary;
    m_index = m_state.rows.isEmpty() ? -1 : std::clamp(index, 0, static_cast<int>(m_state.rows.size()) - 1);
    if (m_recheckOnly && !m_state.recheck.contains(core::ReviewState::key(current()))) {
        const auto following =
            std::ranges::lower_bound(std::as_const(entries), m_index, {}, &ReviewPageList::Entry::sourceRow);
        m_index = following == entries.cend() ? entries.constFirst().sourceRow : following->sourceRow;
        reload = true;
    }
    m_pages.replace(std::move(entries));
    emit mappingChanged();
    if (reload)
        navigate(m_index);
    else
        emit navigationChanged();
    emit stateChanged();
}

void ImageReviewSession::navigate(int row)
{
    if (row < 0 && !m_state.rows.isEmpty())
        return;
    if (row >= m_state.rows.size())
        return;
    m_pendingView.reset();
    m_index = row;
    m_pair.setImageSizes({}, {}, {});
    updateLabels();
    emit currentChanged();
    emit navigationChanged();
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

ReviewMapping ImageReviewSession::pairingChanges(int candidate, int count) const
{
    const auto next = core::pairReviewPages(m_state.rows, m_index, candidate, count);
    ReviewMapping changes;
    QSet<int> previouslyUnpaired;
    for (const auto& row : m_state.rows)
        if (row.a < 0)
            previouslyUnpaired.insert(row.b);
    for (const auto& row : next)
        if (row.a >= 0 ? row != m_state.rows.at(row.a) : !previouslyUnpaired.contains(row.b))
            changes.append(row);
    return changes;
}

QString ImageReviewSession::preview(int candidate, int count) const
{
    QStringList lines;
    for (const auto& row : pairingChanges(candidate, count))
        lines.append(describe(row));
    return lines.join('\n');
}

QVariantMap ImageReviewSession::pairingPreview(int candidate, int count) const
{
    QVariantList rows;
    int paired = 0;
    for (const auto& row : pairingChanges(candidate, count)) {
        const auto* a = row.a >= 0 ? &m_a.pages.at(row.a) : nullptr;
        const auto* b = row.b >= 0 ? &m_b.pages.at(row.b) : nullptr;
        paired += a && b;
        rows.append(QVariantMap{{"original", a ? a->name : QString{}},
                                {"result", b ? b->name : QString{}},
                                {"originalUnreadable", a && a->size.isEmpty()},
                                {"resultUnreadable", b && b->size.isEmpty()}});
    }
    return {{"rows", rows}, {"paired", paired}, {"unpaired", static_cast<int>(rows.size()) - paired}};
}

bool ImageReviewSession::commit(core::ReviewState next, int index)
{
    if (!m_record || loading() || m_intake.pending())
        return false;
    if (next == m_state)
        return true;
    if (auto result = m_record->save(m_draft, next); !result) {
        showError(result.error());
        return false;
    }
    const bool reload = next.rows != m_state.rows || m_index != index;
    m_error.clear();
    m_history.push(
        tr("Image review"),
        [this, before = m_state, old = m_index] {
            m_state = before;
            m_index = old;
        },
        [this, next, index] {
            m_state = next;
            m_index = index;
        });
    m_state = std::move(next);
    publish(index, reload);
    return true;
}

bool ImageReviewSession::assign(int candidate, int count)
{
    if (loading() || !hasBoth() || candidate < -1 || count < 1)
        return false;
    const auto next = core::pairReviewPages(m_state.rows, m_index, candidate, count);
    if (next == m_state.rows)
        return true;
    auto state = m_state;
    state.remap(next);
    return commit(std::move(state), choosingOriginal() ? candidate : m_index);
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
    if (loading() || m_intake.pending() || !(forward ? canRedo() : canUndo()))
        return;
    m_feedback.cancel();
    const auto oldRows = m_state.rows;
    const auto oldIndex = m_index;
    forward ? m_history.redo() : m_history.undo();
    if (auto result = m_record->save(m_draft, m_state); !result) {
        forward ? m_history.undo() : m_history.redo();
        m_index = oldIndex;
        showError(result.error());
        return;
    }
    m_error.clear();
    publish(m_index, oldRows != m_state.rows || oldIndex != m_index);
}

QByteArray ImageReviewSession::recordBytes() const
{
    if (!m_record || loading())
        return {};
    return m_record->encode(m_state).value_or(QByteArray{});
}

bool ImageReviewSession::exportRecord(const QString& path)
{
    if (!m_record || loading())
        return false;
    auto output = *m_record;
    auto result = output.save(path, m_state, true);
    showError(result ? QString{} : result.error());
    return result.has_value();
}
} // namespace labelqt::services
