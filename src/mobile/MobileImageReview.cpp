#include "MobileImageReview.h"
#include <QDir>
#include <algorithm>
#include <utility>

namespace labelqt::mobile {
using services::ReviewSource;

MobileImageReview::MobileImageReview(MobileDocument& document, MobileWorkspaceController& workspace,
                                     QVector<core::LabelGroupStyle> styles)
    : m_document(document), m_workspace(workspace),
      m_session(workspace.root().isEmpty() ? QString{} : QDir(workspace.root()).filePath("image-review"))
{
    m_labels.setGroupStyles(std::move(styles));
    auto* pair = m_session.pair();
    connect(pair, &services::ImageReviewPair::labelsChanged, this,
            [this, pair] { m_labels.refresh(pair->labels(), pair->visibleGroups(), pair->groups()); });
    connect(&workspace, &MobileWorkspaceController::packsChanged, this, &MobileImageReview::refreshPacks);
}

void MobileImageReview::captureProject()
{
    const auto& project = std::as_const(m_document.controller()).project();
    const int index = m_document.pageIndex();
    if (index >= 0 && index < project.images().size())
        m_session.load(true, [project, index, title = m_document.title()](const auto& stop) {
            auto source = ReviewSource::project(project, index, stop);
            if (source)
                source->title = title;
            return source;
        });
}

bool MobileImageReview::begin()
{
    if (m_workspace.busy())
        return false;
    clear();
    refreshPacks();
    captureProject();
    return true;
}

void MobileImageReview::clear()
{
    m_session.clear();
}

void MobileImageReview::chooseWorkspace(const QString& key, bool original)
{
    const auto& entries = m_workspace.workspaces()->entries();
    const auto it = std::ranges::find(entries, key, &services::WorkspaceInfo::id);
    if (it == entries.end() || m_workspace.busy())
        return;
    if (original && m_document.opened() && it->projectPath == m_document.controller().project().filePath()) {
        captureProject();
        return;
    }
    m_session.load(original, [workspace = *it](const auto& stop) -> ReviewSource::Result {
        auto project = services::ProjectTransferService::reviewProject(workspace);
        if (!project)
            return std::unexpected(project.error());
        auto source = ReviewSource::project(*project, 0, stop);
        if (source)
            source->title = workspace.title;
        return source;
    });
}

void MobileImageReview::refreshPacks()
{
    m_packs = services::ReviewPackStore::list(m_workspace.root());
    emit packsChanged();
}

QVariantList MobileImageReview::packs() const
{
    QVariantList result;
    for (const auto& pack : m_packs)
        result.append(QVariantMap{{"key", pack.key}, {"title", pack.title}});
    return result;
}

void MobileImageReview::choosePack(const QString& key, bool original)
{
    const auto it = std::ranges::find(m_packs, key, &services::ReviewPack::key);
    if (it == m_packs.end() || m_workspace.busy())
        return;
    m_session.load(original, [pack = *it, original](const auto& stop) {
        auto source = ReviewSource::directory(pack.directory, stop, original);
        if (source) {
            source->title = pack.title;
            source->packKey = pack.key;
        }
        return source;
    });
}

void MobileImageReview::removePack(const QString& key)
{
    if (!m_session.loading() && !m_session.usesPack(key))
        m_workspace.removeReviewPack(key);
    else
        m_session.showError(tr("Close the current review before removing this image pack."));
}
} // namespace labelqt::mobile
