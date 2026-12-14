#pragma once
#include "mobile/MobileWorkspaceController.h"
#include "services/imagereview/ImageReviewSession.h"
#include "services/transfer/ReviewPackStore.h"

namespace labelqt::mobile {
class MobileImageReview final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QObject* pair READ pair CONSTANT)
    Q_PROPERTY(QObject* labels READ labels CONSTANT)
    Q_PROPERTY(QObject* session READ session CONSTANT)
    Q_PROPERTY(QVariantList packs READ packs NOTIFY packsChanged)
public:
    MobileImageReview(MobileDocument& document, MobileWorkspaceController& workspace,
                      QVector<core::LabelGroupStyle> styles);
    QObject* pair()
    {
        return m_session.pair();
    }
    QObject* labels()
    {
        return &m_labels;
    }
    services::ImageReviewSession* session()
    {
        return &m_session;
    }
    QVariantList packs() const;
    Q_INVOKABLE bool begin();
    Q_INVOKABLE bool shareReport(const QString& name, bool placeholders);
    Q_INVOKABLE bool shareFeedback()
    {
        return m_workspace.shareFeedback(m_session.feedback()->png());
    }
    Q_INVOKABLE bool shareRecord()
    {
        return m_workspace.shareFeedback(m_session.recordBytes(), true);
    }
    Q_INVOKABLE void requestRecord()
    {
        m_waiting = true;
    }
    Q_INVOKABLE void localRecord(const QUrl& path)
    {
        if (path.isLocalFile())
            m_session.intake()->open(path.toLocalFile());
    }
    Q_INVOKABLE void loadRevision(const QString& key, bool pack);
    Q_INVOKABLE void clear();
    Q_INVOKABLE void chooseWorkspace(const QString& key, bool original = false);
    Q_INVOKABLE void choosePack(const QString& key, bool original);
    Q_INVOKABLE void removePack(const QString& key);
signals:
    void packsChanged();

private:
    void refreshPacks();
    services::ImageReviewSession::Loader loader(const services::ReviewOrigin& origin, bool original);
    void choose(services::ReviewOrigin origin, bool original);
    bool m_waiting{};
    MobileDocument& m_document;
    MobileWorkspaceController& m_workspace;
    services::ImageReviewSession m_session;
    MobileLabelModel m_labels;
    QVector<services::ReviewPack> m_packs;
};
} // namespace labelqt::mobile
