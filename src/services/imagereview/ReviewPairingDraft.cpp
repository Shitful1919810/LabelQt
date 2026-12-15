#include "ReviewPairingDraft.h"
#include "ImageReviewSession.h"
#include <QScopedValueRollback>
#include <algorithm>
#include <utility>

namespace labelqt::services {
using core::MatchBasis;
using core::ReviewMapping;
ReviewPairingDraft::ReviewPairingDraft(ImageReviewSession& session) : m_session(session)
{
    connect(&session, &ImageReviewSession::mappingChanged, this, [this] {
        if (!m_applying && !m_base.isEmpty()) {
            discard();
            emit invalidated();
        }
    });
}

void ReviewPairingDraft::begin()
{
    discard();
    if (!m_session.hasBoth() || m_session.loading() || m_session.intake()->pending() || m_session.feedback()->editing())
        return;
    m_base = m_rows = m_session.m_state.rows;
    m_originals = static_cast<int>(m_session.m_a.pages.size());
    m_owner.resize(m_session.m_b.pages.size());
    for (const auto& row : std::as_const(m_base))
        if (row.a < 0)
            m_spares.insert(row.b);
    refresh();
}

void ReviewPairingDraft::discard()
{
    m_history.clear();
    m_rows.clear();
    m_base.clear();
    m_spares.clear();
    m_owner.clear();
    m_matches.clear();
    m_originals = 0;
    refresh();
}

void ReviewPairingDraft::refresh(QString notice)
{
    m_notice = std::move(notice);
    m_lost = 0;
    m_owner.fill(-1);
    for (const auto& r : std::as_const(m_rows)) {
        if (r.b >= 0)
            m_owner[r.b] = r.a;
        if (m_session.m_state.passed.value(r.a, r.b) != r.b)
            ++m_lost;
    }
    ++m_revision;
    emit changed();
}

bool ReviewPairingDraft::apply(int focus)
{
    if (!dirty() || m_session.m_state.rows != m_base || m_session.loading() || m_session.intake()->pending() ||
        m_session.feedback()->editing())
        return false;
    auto state = m_session.m_state;
    state.remap(m_rows);
    QScopedValueRollback guard(m_applying, true);
    if (!m_session.commit(std::move(state), std::clamp(focus, 0, static_cast<int>(m_rows.size()) - 1))) {
        refresh(m_session.error());
        return false;
    }
    m_base = m_rows;
    m_history.clear();
    return true;
}

bool ReviewPairingDraft::stage(ReviewMapping next)
{
    if (m_base.isEmpty() || !core::validReviewMapping(next, m_originals, static_cast<int>(m_owner.size())))
        return false;
    if (next != m_rows) {
        m_history.push({}, [this, before = m_rows] { m_rows = before; }, [this, next] { m_rows = next; });
        m_rows = std::move(next);
    }
    refresh();
    return true;
}

void ReviewPairingDraft::undo()
{
    m_history.undo();
    refresh();
}
void ReviewPairingDraft::redo()
{
    m_history.redo();
    refresh();
}

void ReviewPairingDraft::matchNames()
{
    if (m_matches.isEmpty())
        m_matches = core::matchReviewPages(m_session.m_a.names(), m_session.m_b.names());
    auto next = core::fillReviewGaps(m_rows, m_matches);
    if (m_rows == next)
        refresh(tr("No more unique filename matches."));
    else
        stage(std::move(next));
}

void ReviewPairingDraft::pin(const QList<int>& rows, bool fixed)
{
    auto next = m_rows;
    for (int i : rows) {
        if (i < 0 || i >= m_originals || next.at(i).b < 0)
            continue;
        auto& r = next[i];
        if (fixed)
            r.basis = MatchBasis::Manual;
        else if (r.basis == MatchBasis::Manual) {
            const auto prior = m_base.at(i);
            r.basis = prior.b == r.b && prior.basis != MatchBasis::Manual ? prior.basis : MatchBasis::Adjusted;
        }
    }
    stage(std::move(next));
}

void ReviewPairingDraft::detach(const QList<int>& rows)
{
    stage(core::unpairReviewPages(m_rows, rows));
}

bool ReviewPairingDraft::pair(int a, int b, int count, bool exchange)
{
    if (count < 1 || count > core::reviewPairRange(m_rows, a, b).count ||
        (exchange && (count != 1 || owner(b) < 0 || m_rows.at(a).b < 0)))
        return false;
    return stage(core::pairReviewPages(m_rows, a, b, count, exchange));
}

QVariantMap ReviewPairingDraft::range(int a, int b) const
{
    const auto plan = core::reviewPairRange(m_rows, a, b);
    return {{"count", plan.count}, {"blockedBy", plan.blockedBy}};
}

const ReviewPage* ReviewPairingDraft::page(bool original, int index) const
{
    const auto& pages = (original ? m_session.m_a : m_session.m_b).pages;
    return !m_rows.isEmpty() && index >= 0 && index < pages.size() ? &pages.at(index) : nullptr;
}

QString ReviewPairingDraft::name(bool original, int index) const
{
    const auto* p = page(original, index);
    return p ? p->name : QString{};
}

QUrl ReviewPairingDraft::source(bool original, int index) const
{
    const auto* p = page(original, index);
    return p && !p->size.isEmpty() ? QUrl::fromLocalFile(p->path) : QUrl{};
}

bool ReviewPairingDraft::modified(int index) const
{
    const auto row = m_rows.value(index);
    return row.a >= 0 ? row != m_base.at(row.a) : row.b >= 0 && !m_spares.contains(row.b);
}

QString ReviewPairingDraft::inferenceLabel(MatchBasis basis)
{
    if (basis == MatchBasis::Number)
        return tr("By number");
    if (basis == MatchBasis::Order)
        return tr("By order");
    return {};
}

QVariantMap ReviewPairingDraft::info(int index) const
{
    const auto row = m_rows.value(index);
    return {{"a", row.a},
            {"b", row.b},
            {"before", m_base.value(row.a).b},
            {"fixed", row.basis == MatchBasis::Manual},
            {"inference", inferenceLabel(row.basis)},
            {"modified", modified(index)}};
}

QList<int> ReviewPairingDraft::filtered(int filter, const QString& query) const
{
    QList<int> list;
    const auto key = query.trimmed();
    for (int i = 0; i < m_rows.size(); ++i) {
        const auto& row = m_rows.at(i);
        if ((filter == 1 && row.a >= 0 && row.b >= 0) || (filter == 2 && !modified(i)))
            continue;
        if (key.isEmpty() || QString::number(i + 1) == key || name(true, row.a).contains(key, Qt::CaseInsensitive) ||
            name(false, row.b).contains(key, Qt::CaseInsensitive))
            list.append(i);
    }
    return list;
}

QList<int> ReviewPairingDraft::candidates(bool original, int around, int filter, const QString& query) const
{
    QList<int> list;
    const auto key = query.trimmed();
    const int size = original ? m_originals : static_cast<int>(m_owner.size());
    for (int i = 0; i < size; ++i) {
        if (filter == 0 && key.isEmpty() && std::abs(i - around) > 5)
            continue;
        if (filter == 1 && (original ? m_rows.at(i).b : owner(i)) >= 0)
            continue;
        if (key.isEmpty() || QString::number(i + 1) == key || name(original, i).contains(key, Qt::CaseInsensitive))
            list.append(i);
    }
    return list;
}
} // namespace labelqt::services
