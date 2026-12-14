#include "MobileImageReview.h"
#include <QDir>
#include <algorithm>
#include <utility>

namespace labelqt::mobile {
using services::ImageReviewSession;
using services::ReviewOrigin;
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
    connect(&m_session, &ImageReviewSession::mappingChanged, this, [this] { m_waiting = false; });
    connect(&workspace, &MobileWorkspaceController::reviewRecordReceived, this, [this](const QString& path) {
        if (!std::exchange(m_waiting, false) || !m_session.hasBoth()) {
            m_workspace.showMessage(tr("Reopen the review and select the record again."));
            return;
        }
        m_session.intake()->open(path);
    });
    connect(&workspace, &MobileWorkspaceController::packsChanged, this, &MobileImageReview::refreshPacks);
}

bool MobileImageReview::shareReport(const QString& name, bool placeholders)
{
    using services::ImageReviewReportService;
    using services::WorkspaceStorageService;
    if (m_workspace.busy())
        return false;
    const auto file = WorkspaceStorageService::pdfFileName(name);
    if (!file) {
        m_workspace.showMessage(file.error());
        return false;
    }
    auto content = m_session.report()->take(placeholders);
    if (!content)
        return false;
    return m_workspace.startPdfExport(
        [content = std::move(*content), file = *file, placeholders](const QString& root, const auto& canceled) {
            return WorkspaceStorageService(root).createSharedFile(
                file,
                [&](const QString& path) {
                    return ImageReviewReportService::save(path, content, ImageReviewReportService::Format::Pdf,
                                                          placeholders, canceled);
                },
                canceled,
                [&] {
                    return qMin<qint64>(256LL * 1024 * 1024,
                                        (8LL + content.count * (content.original ? 2 : 1) + content.pages.size()) *
                                            1024 * 1024);
                });
        },
        true);
}

bool MobileImageReview::begin()
{
    if (m_workspace.busy())
        return false;
    refreshPacks();
    const auto& entries = m_workspace.workspaces()->entries();
    const auto& project = std::as_const(m_document.controller()).project();
    const auto it = std::ranges::find(entries, project.filePath(), &services::WorkspaceInfo::projectPath);
    const bool active = m_document.opened() && m_document.pageIndex() >= 0;
    const auto context = active && it != entries.end() ? it->id : QString{};
    if (active && context.isEmpty()) {
        // An in-memory project without a workspace cannot be reopened by a stored key.
        m_session.clear();
        m_session.load(true, [project, index = m_document.pageIndex()](const auto& stop) {
            return ReviewSource::project(project, index, stop);
        });
    }
    else if (!m_session.resume(context,
                               [this](const auto& origin, bool original) { return loader(origin, original); }) &&
             active) {
        chooseWorkspace(context, true);
    }
    return true;
}

void MobileImageReview::clear()
{
    m_session.checkpoint();
    m_session.clear();
}

// Resolve only private inventory keys on the owner thread. Workers never borrow a live document or model.
ImageReviewSession::Loader MobileImageReview::loader(const ReviewOrigin& origin, bool original)
{
    if (origin.kind == ReviewOrigin::Pack) {
        const auto it = std::ranges::find(m_packs, origin.key(), &services::ReviewPack::key);
        if (it == m_packs.end())
            return {};
        return [pack = *it, original](const auto& stop) {
            auto source = ReviewSource::directory(pack.directory, stop, original);
            if (source)
                source->title = pack.title;
            return source;
        };
    }
    if (origin.kind != ReviewOrigin::Workspace)
        return {};
    const auto& entries = m_workspace.workspaces()->entries();
    const auto it = std::ranges::find(entries, origin.key(), &services::WorkspaceInfo::id);
    if (it == entries.end())
        return {};
    const auto& current = std::as_const(m_document.controller()).project();
    if (original && m_document.opened() && it->projectPath == current.filePath()) {
        return [project = current, index = m_document.pageIndex(), title = m_document.title()](const auto& stop) {
            auto source = ReviewSource::project(project, index, stop);
            if (source)
                source->title = title;
            return source;
        };
    }
    return [workspace = *it](const auto& stop) -> ReviewSource::Result {
        auto project = services::ProjectTransferService::reviewProject(workspace);
        if (!project)
            return std::unexpected(project.error());
        auto source = ReviewSource::project(*project, 0, stop);
        if (source)
            source->title = workspace.title;
        return source;
    };
}

void MobileImageReview::choose(ReviewOrigin origin, bool original)
{
    if (m_workspace.busy())
        return;
    if (auto load = loader(origin, original))
        m_session.load(original, std::move(load), std::move(origin));
}

void MobileImageReview::loadRevision(const QString& key, bool pack)
{
    if (m_workspace.busy())
        return;
    const ReviewOrigin origin{pack ? ReviewOrigin::Pack : ReviewOrigin::Workspace, {key}};
    m_session.loadRevision(loader(origin, false), origin);
}

void MobileImageReview::chooseWorkspace(const QString& key, bool original)
{
    choose({ReviewOrigin::Workspace, {key}}, original);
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
    choose({ReviewOrigin::Pack, {key}}, original);
}

void MobileImageReview::removePack(const QString& key)
{
    if (!m_session.loading() && !m_session.usesPack(key))
        m_workspace.removeReviewPack(key);
    else
        m_session.showError(tr("Clear the image sources before removing this image pack."));
}
} // namespace labelqt::mobile
