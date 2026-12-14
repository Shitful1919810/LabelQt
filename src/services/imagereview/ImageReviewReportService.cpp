#include "ImageReviewReportService.h"
#include "FeedbackImage.h"
#include "ImageReviewPair.h"
#include "ReviewReportWriter.h"
#include "core/AtomicFileWriter.h"
#include "services/io/FileRevision.h"
#include <QFileInfo>
#include <QLockFile>
#include <algorithm>

namespace labelqt::services {
namespace {
using Service = ImageReviewReportService;
constexpr qint64 maxOutput = 256LL * 1024 * 1024;
QString failure()
{
    return ImageReviewReportService::tr("Cannot write the report. Check available space or select fewer pages.");
}
QString changed()
{
    return ImageReviewReportService::tr("An image changed. Check the sources and try again.");
}
QString stopped()
{
    return QCoreApplication::translate("ProofreadPdfReport", "Report export canceled.");
}
bool verified(const ReviewPage& page)
{
    const QFileInfo file(page.path);
    if (!file.isFile() || file.isSymLink() || file.size() > FeedbackImage::maxFileBytes)
        return false;
    const auto revision = FileRevision::read(page.path);
    return revision && revision->exists && revision->sha256 == page.digest;
}
bool requiresA(const ReviewReportPage& p)
{
    return std::ranges::any_of(p.entries, [](const auto& e) { return e.original || !e.translation.isEmpty(); });
}
bool requiresB(const ReviewReportPage& p)
{
    return std::ranges::any_of(p.entries, &ReviewReportEntry::result);
}
bool currentEvidence(const ReviewReportEntry& item, const ReviewPage& page)
{
    const auto& issue = item.issue;
    return !issue.detached() && !issue.missing() && (!issue.previous || issue.previous->digest == page.digest);
}

Service::Status render(QIODevice& device, const ReviewReportContent& content, Service::Format format,
                       const Service::Canceled& canceled)
{
    auto writer = format == Service::Format::Pdf ? ReviewReportWriter::pdf(device) : ReviewReportWriter::html(device);
    if (!writer->begin(content))
        return std::unexpected(failure());
    for (const auto& page : content.pages) {
        if (canceled && canceled())
            return std::unexpected(stopped());
        // Hold at most one result page and one decoded reference at a time.
        const bool needB = requiresB(page);
        const QImage b = needB ? FeedbackImage::load(page.b) : QImage{};
        if (needB && b.isNull())
            return std::unexpected(changed());
        const bool needOriginal = std::ranges::any_of(page.entries, &ReviewReportEntry::original);
        const QImage a = needOriginal ? FeedbackImage::load(page.a) : QImage{};
        if (needOriginal && a.isNull())
            return std::unexpected(changed());
        ReportPageView view{page, a, b, {}, {}, {}, {}, needOriginal ? 2 : 3, content.annotated()};
        view.heading = page.row < 0 ? ImageReviewReportService::tr("Unlinked issues")
                                    : ImageReviewReportService::tr("Page %1").arg(page.row + 1);
        if (!page.entries.isEmpty() && page.row >= 0)
            view.name = needB ? page.b.name : page.entries.first().name;
        const auto open = std::ranges::count_if(page.entries, [](const auto& e) { return !e.issue.resolved; });
        view.totals = ImageReviewReportService::tr("Issues: %1   ·   Open: %2   ·   Resolved: %3")
                          .arg(page.entries.size())
                          .arg(open)
                          .arg(page.entries.size() - open);
        if ((content.annotated() || content.overview) && needB && !view.buildOverview(canceled))
            return std::unexpected(failure());
        const auto stop = [&] { return (canceled && canceled()) || device.pos() > maxOutput; };
        if (!writer->page(view, stop) || stop())
            return std::unexpected(failure());
    }
    if (canceled && canceled())
        return std::unexpected(stopped());
    if (!writer->finish())
        return std::unexpected(failure());
    writer.reset();
    if (device.size() > maxOutput || device.size() <= 0)
        return std::unexpected(failure());
    for (const auto& page : content.pages) {
        if (canceled && canceled())
            return std::unexpected(stopped());
        if ((requiresA(page) && !verified(page.a)) || (requiresB(page) && !verified(page.b)))
            return std::unexpected(changed());
    }
    return {};
}
} // namespace

ImageReviewReportService::Status ImageReviewReportService::check(ReviewReportContent& content, const Canceled& canceled)
{
    content.warnings.clear();
    if (!content.count)
        return std::unexpected(tr("No matching issues."));
    for (auto& page : content.pages) {
        if (canceled && canceled())
            return std::unexpected(stopped());
        const bool needsResult =
            std::ranges::any_of(page.entries, [&](const auto& item) { return currentEvidence(item, page.b); });
        const bool resultOk = needsResult && !FeedbackImage::load(page.b).isNull();
        if (canceled && canceled())
            return std::unexpected(stopped());
        const bool needsText =
            std::ranges::any_of(page.entries, [](const auto& item) { return !item.translation.isEmpty(); });
        const bool sourceOk = (content.original || needsText) && !page.a.path.isEmpty() &&
                              (content.original ? !FeedbackImage::load(page.a).isNull() : verified(page.a));
        for (auto& item : page.entries) {
            if (canceled && canceled())
                return std::unexpected(stopped());
            const auto& issue = item.issue;
            item.result = resultOk && currentEvidence(item, page.b);
            item.original =
                content.original && sourceOk &&
                (issue.missing() || (item.result && ImageReviewPair::similarAspect(page.a.size, page.b.size)));
            QStringList reasons;
            if (!issue.missing() && !item.result)
                reasons << tr("Result evidence unavailable");
            if (content.original && !item.original)
                reasons << tr("Original unavailable or not aligned");
            if (!item.translation.isEmpty() && (!sourceOk || (!issue.missing() && !item.result))) {
                item.translation.clear();
                reasons << tr("Translation link unavailable");
            }
            item.warning = reasons.join(QStringLiteral(" · "));
            if (!item.warning.isEmpty())
                content.warnings << QStringLiteral("#%1  %2").arg(issue.number).arg(item.warning);
        }
    }
    return {};
}

ImageReviewReportService::Status ImageReviewReportService::save(const QString& path, const ReviewReportContent& content,
                                                                Format format, bool allowPlaceholders,
                                                                const Canceled& canceled,
                                                                const std::optional<QFileInfo>& replacement)
{
    if (!content.count || (!allowPlaceholders && !content.warnings.isEmpty()))
        return std::unexpected(failure());
    if (canceled && canceled())
        return std::unexpected(stopped());
    try {
        const auto write = [&](QIODevice& stream) { return render(stream, content, format, canceled); };
        if (replacement) {
            // The dialog freezes metadata before asking. Hash on the worker, not on the GUI thread.
            const auto conflict = tr("The destination changed or is not a regular file. Choose the file again.");
            // Serialize the final revision check and commit across LabelQt instances.
            QLockFile lock(path + ".lock");
            if (!lock.tryLock(0))
                return std::unexpected(conflict);
            const QFileInfo current(path);
            if (replacement->absoluteFilePath() != current.absoluteFilePath() || !replacement->isFile() ||
                replacement->isSymLink() || !current.isFile() || current.isSymLink() ||
                current.size() != replacement->size() || current.lastModified() != replacement->lastModified())
                return std::unexpected(conflict);
            const auto before = FileRevision::read(path);
            if (!before || !before->exists)
                return std::unexpected(conflict);
            return core::AtomicFileWriter::streamReplace(path, [&](QIODevice& stream) -> Status {
                if (auto result = write(stream); !result)
                    return result;
                const auto after = FileRevision::read(path);
                if (!after || !before->sameContent(*after) || QFileInfo(path).isSymLink())
                    return std::unexpected(conflict);
                if (canceled && canceled())
                    return std::unexpected(stopped());
                return {};
            });
        }
        auto status = core::AtomicFileWriter::streamNew(path, write, canceled);
        if (!status && canceled && canceled())
            return std::unexpected(stopped());
        return status;
    }
    catch (...) {
        return std::unexpected(failure());
    }
}
} // namespace labelqt::services
