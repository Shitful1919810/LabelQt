#pragma once
#include "services/imagereview/ReviewSource.h"
#include "services/io/ImagePageCache.h"
#include <QFutureWatcher>
#include <functional>
#include <optional>

// One in-flight decode and at most one replacement. Never borrow a page from the live session.
class ReviewPreviewLoader final {
public:
    using Receiver = std::function<void(const QString&, const QImage&)>;
    void request(const labelqt::services::ReviewPage* page, QSize size, Receiver receiver);

private:
    struct Request {
        QString path;
        QByteArray digest;
        QSize size;
        Receiver receive;
        std::shared_ptr<QTemporaryDir> storage;
    };
    void start();
    QFutureWatcher<labelqt::services::ImagePageLoadResult> m_job;
    std::optional<Request> m_pending;
    bool m_running{};
};
