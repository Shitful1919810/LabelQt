#include "ReviewFeedback.h"
#include "FeedbackImage.h"
#include "ImageReviewSession.h"
#include <QFutureWatcher>
#include <QtConcurrentRun>
#include <algorithm>

namespace labelqt::services {
using core::ReviewIssue;
ReviewFeedback::ReviewFeedback(ImageReviewSession& session) : m_session(session)
{
    connect(&session, &ImageReviewSession::mappingChanged, this, &ReviewFeedback::rebuild);
    connect(&session, &ImageReviewSession::currentChanged, this, &ReviewFeedback::cancel);
    connect(&session, &ImageReviewSession::stateChanged, this, [this] {
        if (m_session.loading())
            cancel();
        else
            emit changed();
    });
    connect(session.pair(), &ImageReviewPair::linkChanged, this, &ReviewFeedback::locate);
    connect(session.pair(), &ImageReviewPair::linkChanged, this, &ReviewFeedback::changed);
}
QStringList ReviewFeedback::categories() const
{
    return {tr("Missing text"),    tr("Typo"),  tr("Layout"),        tr("Retouch"),
            tr("Unsuitable font"), tr("Other"), tr("Missing result")};
}

void ReviewFeedback::rebuild()
{
    const auto& state = m_session.m_state;
    QHash<int, int> results;
    for (int i = 0; i < state.rows.size(); ++i)
        if (state.rows.at(i).b >= 0)
            results.insert(state.rows.at(i).b, i);
    const auto names = categories();
    m_issues.clear();
    for (const auto& issue : state.issues) {
        const int row = issue.missing() ? issue.image : results.value(issue.image, -1);
        auto text = QStringLiteral("#%1  %2  ·  %3")
                        .arg(issue.number)
                        .arg(names.at(issue.category), issue.resolved ? tr("Resolved") : tr("Open"));
        if (issue.detached())
            text += tr(" · Unlinked");
        else if (issue.previous && issue.previous->region == issue.region)
            text += tr(" · Earlier position");
        m_issues.append(QVariantMap{
            {"number", issue.number},
            {"row", row},
            {"region", issue.region},
            {"missing", issue.missing()},
            {"resolved", issue.resolved},
            {"note", issue.note},
            {"caption", text},
            {"name", issue.detached() ? issue.previous->name
                                      : (issue.missing() ? m_session.m_a : m_session.m_b).pages.at(issue.image).name}});
    }
    emit changed();
}
QVariantList ReviewFeedback::markers() const
{
    QVariantList items;
    for (const auto& item : m_issues) {
        const auto data = item.toMap();
        if (m_session.index() >= 0 && data["row"].toInt() == m_session.index() && !data["missing"].toBool() &&
            !data["resolved"].toBool() && data["number"].toInt() != m_draft.number)
            items.append(item);
    }
    if (!m_draft.id.isNull() && !m_draft.missing())
        items.append(QVariantMap{{"number", m_draft.number}, {"region", m_draft.region}});
    return items;
}
bool ReviewFeedback::passed() const
{
    return m_session.m_state.passed.contains(m_session.current().a);
}
bool ReviewFeedback::canPass() const
{
    return !m_session.loading() && !m_marking && !m_busy && m_draft.id.isNull() &&
           (passed() || (m_session.pair()->ready() && !m_session.m_state.blocked(m_session.current())));
}
bool ReviewFeedback::canMark() const
{
    return m_session.hasBoth() && !m_session.loading() && !m_busy && m_session.pair()->hasImage(!m_session.hasResult());
}
void ReviewFeedback::togglePass()
{
    if (!canPass())
        return;
    const auto row = m_session.current();
    auto next = m_session.m_state;
    const bool advance = !passed();
    const auto target = m_session.recheckOnly() ? -1 : m_session.nextIndex();
    if (advance) {
        next.recheck.remove(core::ReviewState::key(row));
        next.passed.insert(row.a, row.b);
    }
    else
        next.passed.remove(row.a);
    cancel();
    if (m_session.commit(std::move(next), m_session.index()) && advance && target >= 0)
        m_session.navigate(target);
}
void ReviewFeedback::cancel()
{
    ++m_generation;
    m_locating = false;
    m_draft = {};
    m_marking = false;
    if (!m_png.isEmpty()) {
        m_png.clear();
        emit previewChanged();
    }
    emit dismissed();
    emit changed();
}
void ReviewFeedback::mark()
{
    if (m_marking) {
        cancel();
        return;
    }
    if (!canMark())
        return;
    cancel();
    if (!m_session.hasResult()) {
        m_draft = {QUuid::createUuid(),
                   m_session.m_state.nextNumber,
                   m_session.current().a,
                   ReviewIssue::Missing,
                   {0, 0, 1, 1},
                   {},
                   false};
        emit changed();
        emit editRequested(0, ReviewIssue::Missing, {}, false);
        return;
    }
    m_session.pair()->setPeeking(false);
    m_session.pair()->setOriginalPinned(false);
    m_marking = true;
    emit changed();
}
bool ReviewFeedback::redraw(int category, QString note, bool resolved)
{
    if (!canMark() || m_draft.missing() || !updateDraft(category, std::move(note), resolved))
        return false;
    m_session.pair()->setOriginalPinned(false);
    m_marking = true;
    emit redrawing();
    emit changed();
    return true;
}
void ReviewFeedback::select(QRectF region)
{
    if (!m_marking || !canMark() || !m_session.hasResult())
        return;
    auto draft = m_draft;
    if (draft.id.isNull())
        draft = {QUuid::createUuid(), m_session.m_state.nextNumber, m_session.current().b, 0, region, {}, false};
    draft.region = region;
    if (!draft.valid())
        return;
    m_draft = draft;
    m_marking = false;
    emit changed();
    emit editRequested(draft.number == m_session.m_state.nextNumber ? 0 : draft.number, draft.category, draft.note,
                       draft.resolved);
}
void ReviewFeedback::open(int number)
{
    if (m_session.loading() || m_busy)
        return;
    const auto& state = m_session.m_state;
    const auto it = std::ranges::find(state.issues, number, &ReviewIssue::number);
    if (it == state.issues.end())
        return;
    auto issue = *it;
    if (issue.detached()) {
        if (!m_session.hasResult()) {
            m_session.showError(tr("Select a result page to reattach this issue."));
            return;
        }
        issue.image = m_session.current().b;
        m_session.showError(tr("Saving will attach this issue to the current result page."));
    }
    const auto row = std::ranges::find_if(state.rows, [&](auto r) { return issue.belongs(r); });
    if (row == state.rows.end())
        return;
    const int index = static_cast<int>(row - state.rows.begin());
    if (m_session.recheckOnly() && !state.recheck.contains(core::ReviewState::key(*row)))
        m_session.setRecheckOnly(false);
    if (index != m_session.index())
        m_session.navigate(index);
    else
        cancel();
    m_session.pair()->setOriginalPinned(issue.missing());
    m_draft = issue;
    m_locating = !issue.missing();
    locate();
    emit changed();
    emit editRequested(number, issue.category, issue.note, issue.resolved);
}
void ReviewFeedback::locate()
{
    auto* pair = m_session.pair();
    if (!m_locating || !pair->hasImage(false))
        return;
    // The second decoder can re-link the views and reset B to A's newly fitted pose.
    m_locating = m_session.hasOriginal() && !pair->hasImage(true);
    pair->result()->moveTo(m_draft.region.center(), pair->result()->zoom());
}

bool ReviewFeedback::recordPreview()
{
    return !m_png.isEmpty() && record();
}
bool ReviewFeedback::record()
{
    if (m_busy || m_draft.id.isNull())
        return false;
    auto next = m_session.m_state;
    return next.put(m_draft, m_session.current()) && m_session.commit(std::move(next), m_session.index());
}
bool ReviewFeedback::remove()
{
    auto next = m_session.m_state;
    if (!next.issues.removeIf([this](const auto& issue) { return issue.id == m_draft.id; }))
        return false;
    if (!m_session.commit(std::move(next), m_session.index()))
        return false;
    cancel();
    return true;
}
bool ReviewFeedback::save(int category, QString note, bool resolved)
{
    if (!updateDraft(category, std::move(note), resolved) || !record())
        return false;
    cancel();
    return true;
}
bool ReviewFeedback::updateDraft(int category, QString note, bool resolved)
{
    if (m_busy || m_session.loading() || m_draft.id.isNull())
        return false;
    auto issue = m_draft;
    issue.note = note.trimmed();
    issue.resolved = resolved;
    issue.category = category;
    if (issue.missing() != m_draft.missing() || !issue.valid() || !issue.belongs(m_session.current())) {
        m_session.showError(tr("Check the selection and keep the note within 240 characters."));
        return false;
    }
    if (!m_png.isEmpty()) {
        m_png.clear();
        emit previewChanged();
    }
    m_draft = issue;
    return true;
}
QUrl ReviewFeedback::preview() const
{
    return m_png.isEmpty() ? QUrl{} : QUrl::fromEncoded("data:image/png;base64," + m_png.toBase64());
}
bool ReviewFeedback::render(int category, QString note, bool resolved, bool withOriginal)
{
    if (!updateDraft(category, std::move(note), resolved))
        return false;
    const auto issue = m_draft;
    FeedbackImage request{*m_session.page(issue.missing()), {}, issue, categories().at(issue.category)};
    if (!issue.missing() && withOriginal && m_session.pair()->similarAspect() && m_session.hasOriginal())
        request.original = *m_session.page(true);
    m_busy = true;
    emit changed();
    auto* job = new QFutureWatcher<QByteArray>(this);
    connect(job, &QFutureWatcherBase::finished, this, [this, job, generation = m_generation] {
        job->deleteLater();
        m_busy = false;
        emit changed();
        if (generation != m_generation)
            return;
        m_png = job->result();
        if (m_png.isEmpty())
            m_session.showError(tr("Cannot render feedback. Check image size and reload changed files."));
        else
            emit previewChanged();
    });
    job->setFuture(QtConcurrent::run([request] {
        try {
            return request.render();
        }
        catch (...) {
            return QByteArray{};
        }
    }));
    return true;
}
} // namespace labelqt::services
