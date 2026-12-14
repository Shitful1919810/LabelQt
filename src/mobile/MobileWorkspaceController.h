#pragma once

#include "MobileWorkspaceModel.h"
#include "mobile/MobileDocument.h"
#include "services/transfer/ProjectTransferService.h"
#include <QFutureWatcher>
#include <QSortFilterProxyModel>
#include <QTimer>
#include <atomic>
#include <functional>
#include <memory>

namespace labelqt::mobile {

class MobileWorkspaceController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QAbstractItemModel* workspaces READ workspaces CONSTANT)
    Q_PROPERTY(QAbstractItemModel* homeProjects READ homeProjects CONSTANT)
    Q_PROPERTY(QString incomingName READ incomingName NOTIFY incomingChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(bool lastExportIsReview READ lastExportIsReview NOTIFY changed)
    Q_PROPERTY(QString lastExport READ lastExport NOTIFY changed)
    Q_PROPERTY(QString suggestedShareName READ suggestedShareName NOTIFY changed)
    Q_PROPERTY(QString suggestedReportName READ suggestedReportName NOTIFY changed)
    Q_PROPERTY(bool reportExporting READ reportExporting NOTIFY changed)
public:
    MobileWorkspaceController(MobileDocument& document, QString root, QObject* parent = nullptr);
    ~MobileWorkspaceController() override;
    MobileWorkspaceModel* workspaces()
    {
        return &m_workspaces;
    }
    QAbstractItemModel* homeProjects()
    {
        return &m_homeProjects;
    }
    Q_INVOKABLE void filterHome(const QString& query, bool byName);
    bool busy() const
    {
        return m_busy;
    }
    QString message() const
    {
        return m_message;
    }
    bool lastExportIsReview() const
    {
        return (!m_lastExport.isEmpty() && m_reviewPdf) || m_lastExport.endsWith(".labelqt-qc.json") ||
               m_lastExport.endsWith(".png");
    }
    QString lastExport() const
    {
        return m_lastExport;
    }
    Q_INVOKABLE void importLocal(const QUrl& url);
    const QString& root() const
    {
        return m_root;
    }
    QString incomingName() const;
    void offerReceived(const QString& path, const QString& displayName);
    Q_INVOKABLE void offerLocal(const QUrl& url);
    Q_INVOKABLE void resolveIncoming(bool confirmed, bool forReview);
    bool removeReviewPack(const QString& key);
    Q_INVOKABLE bool openWorkspace(const QString& id);
    bool shareFeedback(const QByteArray& bytes, bool record = false);
    Q_INVOKABLE bool exportProject(const QString& fileName);
    Q_INVOKABLE bool exportProofreadingPdf(const QString& fileName, bool currentPage);
    Q_INVOKABLE bool shareLastExport();
    Q_INVOKABLE void cancelReportExport();
    bool reportExporting() const
    {
        return m_busy && bool(m_reportCancel);
    }
    QString suggestedReportName() const;
    Q_INVOKABLE bool renameWorkspace(const QString& id, const QString& title);
    Q_INVOKABLE bool deleteWorkspace(const QString& id);
    QString suggestedShareName() const;
    Q_INVOKABLE void clearMessage();
    void showMessage(const QString& message);
    using PdfExport = std::function<std::expected<QString, QString>(const QString&, const std::function<bool()>&)>;
    bool startPdfExport(PdfExport exportPdf, bool review);
signals:
    void changed();
    void incomingChanged();
    void packsChanged();
    void reviewRecordReceived(const QString& path);
    void exportReady(QString path);

private:
    struct Result {
        QString error;
        QString exportPath;
        QVector<services::WorkspaceInfo> workspaces;
    };
    struct Input {
        QString path;
        bool adjacentImages;
        bool inbox;
        QString displayName;
        bool pack{};
    };
    bool checkInbox(const QString& path);
    void offer(Input input);
    QList<Input> m_offers;
    QString m_activeInput;
    void import(Input input);
    void startNextImport();
    void startMaintenance();
    void refreshActiveReview();
    bool activeReview();
    enum class Operation { Import, Export, Maintenance, Pack };
    Operation m_operation = Operation::Maintenance;
    QTimer m_cleanupTimer;
    MobileDocument& m_document;
    QString m_root;
    MobileWorkspaceModel m_workspaces;
    QSortFilterProxyModel m_homeProjects;
    QFutureWatcher<Result> m_job;
    QList<Input> m_pending;
    QString m_message;
    QString m_lastExport;
    bool m_busy = false;
    bool m_reviewPdf{};
    std::shared_ptr<std::atomic_bool> m_reportCancel;
    QUuid m_reviewSession;
    QStringList m_reviewComments;
    bool m_reviewActive = false;
};
} // namespace labelqt::mobile
