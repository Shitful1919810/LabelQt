#pragma once

#include "services/project/ProjectController.h"
#include <QPointer>

namespace labelqt::services {

// A reload invalidates history even when persistent IDs match. Save As keeps the session.
class DocumentSessionGuard final {
public:
    explicit DocumentSessionGuard(ProjectController& owner) : m_owner(&owner), m_session(owner.documentSession()) {}

    bool current() const noexcept
    {
        return m_owner && m_owner->isOwnerThread() && m_owner->documentSession() == m_session;
    }

private:
    QPointer<ProjectController> m_owner;
    QUuid m_session;
};

} // namespace labelqt::services
