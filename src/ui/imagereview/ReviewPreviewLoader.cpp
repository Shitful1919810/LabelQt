#include "ReviewPreviewLoader.h"
#include <QtConcurrentRun>
#include <utility>

void ReviewPreviewLoader::request(const labelqt::services::ReviewPage* page, QSize size, Receiver receiver)
{
    m_pending.reset();
    if (page && !page->size.isEmpty() && !page->digest.isEmpty())
        m_pending.emplace(Request{page->path, page->digest, size, std::move(receiver), page->storage});
    else if (m_running)
        m_pending.emplace();
    if (!m_running && m_pending)
        start();
}

void ReviewPreviewLoader::start()
{
    auto next = std::exchange(m_pending, {}).value();
    if (next.path.isEmpty())
        return;
    m_running = true;
    const auto path = next.path;
    const auto size = next.size;
    const auto storage = next.storage;
    QObject::connect(
        &m_job, &QFutureWatcherBase::finished, &m_job,
        [this, next = std::move(next)] {
            m_running = false;
            if (m_pending) {
                start();
                return;
            }
            const auto result = m_job.result();
            next.receive(next.path, result.sourceRevision.sha256 == next.digest ? result.image : QImage{});
        },
        Qt::SingleShotConnection);
    m_job.setFuture(QtConcurrent::run([path, size, storage] {
        try {
            const auto load = labelqt::services::ImagePageCache::previewLoader(32LL * 1024 * 1024);
            return load(path, size);
        }
        catch (...) {
            return labelqt::services::ImagePageLoadResult{};
        }
    }));
}
