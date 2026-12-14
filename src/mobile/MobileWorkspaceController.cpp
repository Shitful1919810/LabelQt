#include "MobileWorkspaceController.h"
#include "core/AtomicFileWriter.h"
#include "services/proofread/ReviewRoundService.h"
#include "services/transfer/ProofreadReportShareService.h"
#include <QFile>

#include "services/transfer/ReviewPackStore.h"
#include <QDir>
#include <QFileInfo>
#include <QScopeGuard>
#include <QTimer>
#include <QtConcurrentRun>
#include <algorithm>

namespace labelqt::mobile {
void MobileWorkspaceController::filterHome(const QString& query, bool byName)
{
    m_homeProjects.setFilterFixedString(query.trimmed());
    m_homeProjects.setSortRole(byName ? MobileWorkspaceModel::TitleRole : MobileWorkspaceModel::ModifiedRole);
    m_homeProjects.sort(0, byName ? Qt::AscendingOrder : Qt::DescendingOrder);
}

MobileWorkspaceController::MobileWorkspaceController(MobileDocument& document, QString root, QObject* parent)
    : QObject(parent), m_document(document), m_root(std::move(root))
{
    m_homeProjects.setSourceModel(&m_workspaces);
    m_homeProjects.setFilterRole(MobileWorkspaceModel::TitleRole);
    m_homeProjects.setFilterCaseSensitivity(Qt::CaseInsensitive);
    m_homeProjects.setSortLocaleAware(true);
    filterHome({}, false);
    connect(&document.controller(), &services::ProjectController::storageChanged, this, [this] {
        m_workspaces.refreshSavedTime(m_document.controller().project().filePath());
        refreshActiveReview();
    });
    connect(&document, &MobileDocument::changed, this, &MobileWorkspaceController::refreshActiveReview);
    connect(&m_cleanupTimer, &QTimer::timeout, this, &MobileWorkspaceController::startMaintenance);
    m_cleanupTimer.start(60 * 60 * 1000);
    QTimer::singleShot(0, this, &MobileWorkspaceController::startMaintenance);
    connect(&m_job, &QFutureWatcher<Result>::finished, this, [this] {
        const auto completedOperation = m_operation;
        try {
            const auto result = m_job.result();
            if (m_operation == Operation::Pack) {
                m_message = result.error;
            }
            else {
                auto entries = result.workspaces;
                // A worker's disk snapshot may predate edits to the active document.
                const auto& project = m_document.controller().project();
                const bool active = activeReview();
                for (auto& entry : entries)
                    if (entry.projectPath == project.filePath())
                        entry.reviewActive = active;
                m_workspaces.replace(std::move(entries));
                if (m_operation == Operation::Export)
                    m_lastExport = m_reportCancel && m_reportCancel->load() ? QString{} : result.exportPath;
                if (m_operation != Operation::Maintenance || !result.error.isEmpty())
                    m_message = !result.error.isEmpty()            ? result.error
                                : m_operation == Operation::Import ? tr("Project imported. Select it to open.")
                                                                   : QString{};
            }
        }
        catch (const std::exception& e) {
            m_message = QString::fromUtf8(e.what());
            m_lastExport.clear();
        }
        catch (...) {
            m_message = tr("The file operation failed. Existing workspaces were kept.");
            m_lastExport.clear();
        }
        m_activeInput.clear();
        m_busy = false;
        m_reportCancel.reset();
        const auto exportPath = completedOperation == Operation::Export ? m_lastExport : QString{};
        emit changed();
        if (completedOperation == Operation::Pack)
            emit packsChanged();
        if (!exportPath.isEmpty())
            emit exportReady(exportPath);
        QTimer::singleShot(0, this, &MobileWorkspaceController::startNextImport);
    });
}

MobileWorkspaceController::~MobileWorkspaceController()
{
    cancelReportExport();
    disconnect(&m_job, nullptr, this, nullptr);
    m_cleanupTimer.stop();
    disconnect(&m_cleanupTimer, nullptr, this, nullptr);
    disconnect(&m_document.controller(), nullptr, this, nullptr);
}

void MobileWorkspaceController::showMessage(const QString& message)
{
    m_message = message;
    emit changed();
}

void MobileWorkspaceController::refreshActiveReview()
{
    m_workspaces.setReviewActive(m_document.controller().project().filePath(), activeReview());
}

bool MobileWorkspaceController::activeReview()
{
    const auto& project = m_document.controller().project();
    const auto session = m_document.controller().documentSession();
    if (session == m_reviewSession && project.commentLines() == m_reviewComments)
        return m_reviewActive;
    m_reviewSession = session;
    m_reviewComments = project.commentLines();
    const auto round = services::ReviewRoundService::read(project);
    m_reviewActive = round && *round && !(**round).after;
    return m_reviewActive;
}

void MobileWorkspaceController::clearMessage()
{
    showMessage({});
}

void MobileWorkspaceController::importLocal(const QUrl& url)
{
    if (!url.isLocalFile()) {
        showMessage(tr("Select a local archive or TXT file."));
        return;
    }
    import({url.toLocalFile(), true, false, {}});
}

bool MobileWorkspaceController::checkInbox(const QString& path)
{
    const auto inbox = QDir(m_root).filePath("inbox");
    const QFileInfo info(path);
    if (m_root.isEmpty() || QFileInfo(inbox).isSymLink() || !QFileInfo(inbox).isDir() || info.isSymLink() ||
        !info.isFile() || info.dir().canonicalPath() != QFileInfo(inbox).canonicalFilePath()) {
        showMessage(tr("The received file is outside the private inbox."));
        return false;
    }
    return true;
}

void MobileWorkspaceController::offerReceived(const QString& path, const QString& displayName)
{
    if (!checkInbox(path))
        return;
    if (path.endsWith(".json")) {
        emit reviewRecordReceived(path);
        QFile::remove(path);
        return;
    }
    offer({path, false, true, displayName});
}

void MobileWorkspaceController::offerLocal(const QUrl& url)
{
    if (url.isLocalFile())
        offer({url.toLocalFile(), true, false, {}});
}

QString MobileWorkspaceController::incomingName() const
{
    if (m_offers.isEmpty())
        return {};
    const auto& input = m_offers.first();
    return input.displayName.isEmpty() ? QFileInfo(input.path).fileName() : input.displayName;
}

void MobileWorkspaceController::offer(Input input)
{
    // Do not let a redelivered intent remove a staged file from an earlier job.
    const auto duplicate = [&](const Input& item) { return item.path == input.path; };
    if (input.path == m_activeInput || std::ranges::any_of(m_pending, duplicate) ||
        std::ranges::any_of(m_offers, duplicate))
        return;
    if (m_offers.size() + m_pending.size() >= 3) {
        if (input.inbox)
            QFile::remove(input.path);
        showMessage(tr("Finish pending imports before adding more files."));
        return;
    }
    m_offers.append(std::move(input));
    if (m_offers.size() == 1)
        emit incomingChanged();
}

void MobileWorkspaceController::resolveIncoming(bool confirmed, bool forReview)
{
    if (m_offers.isEmpty())
        return;
    auto input = m_offers.takeFirst();
    if (!input.inbox || checkInbox(input.path)) {
        if (confirmed) {
            input.pack = forReview;
            import(std::move(input));
        }
        else if (input.inbox)
            QFile::remove(input.path);
    }
    emit incomingChanged();
}

bool MobileWorkspaceController::removeReviewPack(const QString& key)
{
    if (m_busy || !m_pending.isEmpty())
        return false;
    m_busy = true;
    m_operation = Operation::Pack;
    m_message.clear();
    emit changed();
    m_job.setFuture(QtConcurrent::run([root = m_root, key] {
        const auto result = services::ReviewPackStore::remove(root, key);
        return Result{result ? QString{} : result.error(), {}, {}};
    }));
    return true;
}

void MobileWorkspaceController::import(Input input)
{
    if (m_pending.size() >= 3) {
        showMessage(tr("Finish pending imports before adding more files."));
        return;
    }
    m_pending.append(std::move(input));
    startNextImport();
}

void MobileWorkspaceController::startNextImport()
{
    if (m_busy || m_pending.isEmpty())
        return;
    const Input input = m_pending.takeFirst();
    m_activeInput = input.path;
    m_busy = true;
    m_operation = input.pack ? Operation::Pack : Operation::Import;
    if (!input.pack)
        m_lastExport.clear();
    m_message = tr("Importing a private copy...");
    emit changed();
    m_job.setFuture(QtConcurrent::run([root = m_root, input] {
        // Only transport-owned copies are released, never local picker sources.
        const auto release = qScopeGuard([&] {
            if (input.inbox)
                QFile::remove(input.path);
        });
        if (input.pack) {
            const auto imported = services::ReviewPackStore::importPack(root, input.path, input.displayName);
            return Result{imported ? QString{} : imported.error(), {}, {}};
        }
        services::ProjectTransferService transfer(root);
        const auto result = transfer.importFile(input.path, input.adjacentImages, input.displayName);
        return Result{result ? QString{} : result.error(), {}, transfer.listWorkspaces()};
    }));
}

bool MobileWorkspaceController::openWorkspace(const QString& id)
{
    if (m_busy)
        return false;
    for (const auto& workspace : m_workspaces.entries())
        if (workspace.id == id) {
            const bool opened = m_document.openProject(workspace.projectPath, workspace.title);
            if (opened)
                clearMessage();
            return opened;
        }
    showMessage(tr("The workspace is no longer available."));
    return false;
}

QString MobileWorkspaceController::suggestedShareName() const
{
    for (const auto& workspace : m_workspaces.entries())
        if (workspace.projectPath == m_document.controller().project().filePath())
            return workspace.archiveName;
    return services::WorkspaceStorageService::suggestedArchiveName(m_document.title());
}

QString MobileWorkspaceController::suggestedReportName() const
{
    return QFileInfo(suggestedShareName()).completeBaseName() + "-proofreading.pdf";
}

bool MobileWorkspaceController::shareLastExport()
{
    if (m_busy || m_lastExport.isEmpty())
        return false;
    const auto path = services::WorkspaceStorageService(m_root).validateSharedFile(m_lastExport);
    if (!path) {
        m_lastExport.clear();
        showMessage(path.error());
        return false;
    }
    clearMessage();
    emit exportReady(*path);
    return true;
}

void MobileWorkspaceController::cancelReportExport()
{
    if (m_reportCancel)
        m_reportCancel->store(true);
}

bool MobileWorkspaceController::exportProofreadingPdf(const QString& fileName, bool currentPage)
{
    if (m_busy || !m_document.opened() || !m_document.save())
        return false;
    const auto name = services::WorkspaceStorageService::pdfFileName(fileName);
    if (!name) {
        showMessage(name.error());
        return false;
    }
    const auto snapshot = m_document.controller().project();
    const QUuid page = currentPage ? QUuid(m_document.pageId()) : QUuid{};
    return startPdfExport(
        [snapshot, page, name = *name](const QString& root, const auto& canceled) {
            return services::ProofreadReportShareService::exportPdf(root, snapshot, name, page, canceled);
        },
        false);
}

bool MobileWorkspaceController::startPdfExport(PdfExport exportPdf, bool review)
{
    if (m_busy)
        return false;
    m_reviewPdf = review;
    m_reportCancel = std::make_shared<std::atomic_bool>(false);
    m_busy = true;
    m_operation = Operation::Export;
    m_lastExport.clear();
    m_message = tr("Preparing PDF report...");
    emit changed();
    m_job.setFuture(QtConcurrent::run([root = m_root, exportPdf = std::move(exportPdf), canceled = m_reportCancel] {
        services::ProjectTransferService transfer(root);
        const auto cleaned = services::WorkspaceStorageService(root).cleanDisposableFiles();
        const auto result = exportPdf(root, [canceled] { return canceled->load(); });
        return Result{!result    ? result.error()
                      : !cleaned ? cleaned.error()
                                 : QString{},
                      result ? *result : QString{}, transfer.listWorkspaces()};
    }));
    return true;
}

bool MobileWorkspaceController::shareFeedback(const QByteArray& bytes, bool record)
{
    if (m_busy || bytes.isEmpty())
        return false;
    m_busy = true;
    m_operation = Operation::Export;
    m_lastExport.clear();
    m_message.clear();
    emit changed();
    m_job.setFuture(QtConcurrent::run([root = m_root, bytes, record] {
        const auto result = services::WorkspaceStorageService(root).createSharedFile(
            record ? "review.labelqt-qc.json" : "feedback.png",
            [&](const QString& path) { return core::AtomicFileWriter::writeNew(path, bytes); }, {},
            [&] { return bytes.size(); });
        return Result{result ? QString{} : result.error(), result ? *result : QString{},
                      services::ProjectTransferService(root).listWorkspaces()};
    }));
    return true;
}
bool MobileWorkspaceController::exportProject(const QString& fileName)
{
    if (m_busy || !m_document.opened() || !m_document.save())
        return false;
    const auto name = services::WorkspaceStorageService::archiveFileName(fileName);
    if (!name) {
        showMessage(name.error());
        return false;
    }
    const auto snapshot = m_document.controller().project();
    m_busy = true;
    m_operation = Operation::Export;
    m_lastExport.clear();
    m_reviewPdf = false;
    m_message = tr("Preparing a verified ZIP...");
    emit changed();
    m_job.setFuture(QtConcurrent::run([root = m_root, snapshot, fileName = *name] {
        services::ProjectTransferService transfer(root);
        const auto cleaned = services::WorkspaceStorageService(root).cleanDisposableFiles();
        const auto result = transfer.exportZip(snapshot, fileName);
        if (!cleaned && result)
            return Result{cleaned.error(), *result, transfer.listWorkspaces()};
        return Result{result ? QString{} : result.error(), result ? *result : QString{}, transfer.listWorkspaces()};
    }));
    return true;
}

bool MobileWorkspaceController::renameWorkspace(const QString& id, const QString& title)
{
    if (m_busy)
        return false;
    const auto result = services::WorkspaceStorageService(m_root).rename(id, title);
    if (!result) {
        showMessage(result.error());
        return false;
    }
    auto entries = m_workspaces.entries();
    for (auto& workspace : entries)
        if (workspace.id == id) {
            workspace.title = result->title;
            workspace.modifiedAt = result->modifiedAt;
        }
    m_workspaces.replace(std::move(entries));
    if (result->projectPath == m_document.controller().project().filePath())
        m_document.setTitle(result->title);
    clearMessage();
    return true;
}

bool MobileWorkspaceController::deleteWorkspace(const QString& id)
{
    if (m_busy)
        return false;
    auto entries = m_workspaces.entries();
    const auto it = std::find_if(entries.begin(), entries.end(), [&id](const auto& w) { return w.id == id; });
    if (it == entries.end())
        return false;
    const bool current = it->projectPath == m_document.controller().project().filePath();
    if (current && !m_document.save())
        return false;
    const auto result = services::WorkspaceStorageService(m_root).remove(id);
    if (!result) {
        showMessage(result.error());
        return false;
    }
    entries.erase(it);
    m_workspaces.replace(std::move(entries));
    if (current)
        m_document.closeRemovedProject();
    clearMessage();
    startMaintenance();
    return true;
}

void MobileWorkspaceController::startMaintenance()
{
    if (m_busy || !m_pending.isEmpty())
        return;
    m_operation = Operation::Maintenance;
    m_busy = true;
    emit changed();
    m_job.setFuture(QtConcurrent::run([root = m_root] {
        const auto result = services::WorkspaceStorageService(root).cleanDisposableFiles();
        return Result{result ? QString{} : result.error(), {}, services::ProjectTransferService(root).listWorkspaces()};
    }));
}
} // namespace labelqt::mobile
