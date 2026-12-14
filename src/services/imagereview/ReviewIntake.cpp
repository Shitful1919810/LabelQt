#include "ReviewIntake.h"
#include "ImageReviewSession.h"
#include "core/AtomicFileWriter.h"
#include <QDateTime>
#include <QDir>
#include <QFile>

namespace labelqt::services {
QString ReviewIntake::folder() const
{
    return QDir(m_session.m_storage).filePath("history");
}
QStringList ReviewIntake::copies() const
{
    if (m_session.m_storage.isEmpty() || QFileInfo(folder()).isSymLink())
        return {};
    return QDir(folder()).entryList({"*.labelqt-qc.json"}, QDir::Files | QDir::NoSymLinks, QDir::Name | QDir::Reversed);
}
bool ReviewIntake::restore(const QString& name)
{
    return copies().contains(name) && open(QDir(folder()).filePath(name));
}
bool ReviewIntake::removeCopy(const QString& name)
{
    return copies().contains(name) && QFile::remove(QDir(folder()).filePath(name));
}

bool ReviewIntake::open(const QString& path)
{
    if (!m_session.m_record || pending() || m_session.loading() || m_session.feedback()->editing())
        return false;
    auto snapshot = ReviewRecord::inspect(path);
    if (!snapshot) {
        m_session.showError(snapshot.error());
        return false;
    }
    m_incoming = std::move(*snapshot);
    auto source = m_session.m_b;
    source.title = QFileInfo(path).fileName();
    return stage(std::move(source));
}
bool ReviewIntake::stage(ReviewSource source)
{
    if (!m_session.m_record || pending() || m_session.loading() || m_session.feedback()->editing())
        return false;
    m_candidate = std::move(source);
    m_patch = false;
    plan();
    emit ready();
    return true;
}
void ReviewIntake::plan()
{
    if (m_incoming)
        m_plan = ReviewRevision::plan(*m_incoming, m_session.m_a, m_session.m_b, false, true);
    else
        m_plan = ReviewRevision::plan({m_session.m_a, m_session.m_b, m_session.m_state}, m_session.m_a, *m_candidate,
                                      m_patch, false);
    // Bind the destination revision during preview, not after confirmation.
    m_target.reset();
    if (m_plan.error.isEmpty()) {
        m_target.emplace(m_session.m_a, m_plan.result);
        m_targetPath = QDir(m_session.m_storage).filePath(m_target->key() + ".labelqt-qc.json");
        if (m_targetPath == m_session.m_draft)
            m_target = m_session.m_record;
        else if (!m_session.m_storage.isEmpty() && QFileInfo::exists(m_targetPath)) {
            if (auto existing = m_target->read(m_targetPath); !existing)
                m_plan.error = existing.error();
        }
    }
    emit changed();
}
void ReviewIntake::setPatch(bool patch)
{
    if (!pending() || importing() || m_patch == patch)
        return;
    m_patch = patch;
    plan();
}
void ReviewIntake::discard()
{
    if (!pending())
        return;
    m_candidate.reset();
    m_incoming.reset();
    m_plan = {};
    m_target.reset();
    m_targetPath.clear();
    emit changed();
}

bool ReviewIntake::apply()
{
    auto& s = m_session;
    if (!pending() || !error().isEmpty() || s.loading() || !s.m_record || s.feedback()->editing())
        return false;
    if (!m_target)
        return false;
    const auto failure = [this] {
        m_plan.error = tr("Cannot save the revision. Check storage and reload the latest record.");
        emit changed();
        return false;
    };
    if (s.m_storage.isEmpty() || !QDir().mkpath(s.m_storage))
        return failure();
    // Different manifests already have distinct drafts. Preserve a discoverable copy of the
    // departing review, and never replace a destination without a verified recovery copy.
    const auto backup = [&](const QByteArray& bytes) {
        if (bytes.isEmpty())
            return true;
        if (QFileInfo(folder()).isSymLink() || !QDir().mkpath(folder()))
            return false;
        const auto name = QDateTime::currentDateTime().toString("yyyy-MM-dd HH-mm-ss ") +
                          QUuid::createUuid().toString(QUuid::WithoutBraces).left(8) + ".labelqt-qc.json";
        return core::AtomicFileWriter::writeNew(QDir(folder()).filePath(name), bytes).has_value();
    };
    const auto prior = s.m_record->verifiedBytes(s.m_draft);
    const auto destination = m_targetPath == s.m_draft ? prior : m_target->verifiedBytes(m_targetPath);
    if (!prior || !destination || !backup(*prior) || (m_targetPath != s.m_draft && !backup(*destination)) ||
        !m_target->save(m_targetPath, m_plan.state))
        return failure();
    s.m_history.clear();
    s.m_draft = m_targetPath;
    s.m_record = std::move(m_target);
    s.m_b = std::move(m_plan.result);
    s.m_state = std::move(m_plan.state);
    s.m_recheckOnly = m_plan.first >= 0;
    const auto first = s.m_recheckOnly ? m_plan.first : s.index();
    s.m_error.clear();
    discard();
    s.publish(first, true);
    s.checkpoint();
    return true;
}
} // namespace labelqt::services
