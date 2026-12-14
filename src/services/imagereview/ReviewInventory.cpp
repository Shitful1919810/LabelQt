#include "ReviewInventory.h"
#include "services/project/ProjectCreationService.h"
#include "services/transfer/TransferSupport.h"
#include <QDir>
#include <QFileInfo>
#include <algorithm>

namespace labelqt::services {
namespace {
QString key(QString path)
{
    return path.normalized(QString::NormalizationForm_C).toCaseFolded();
}

bool history(const QString& path)
{
    return path.split('/').contains("_history", Qt::CaseInsensitive);
}

struct Budget {
    qint64 bytes;
    qsizetype labels;
    int documents{64};
};

void checkBudget(bool valid)
{
    transfer::require(valid, ProjectTransferService::tr("Transfer size limit exceeded."));
}

std::optional<core::Project> readCandidate(const QString& path, const TransferLimits& limits, Budget& budget)
{
    const auto size = QFileInfo(path).size();
    checkBudget(--budget.documents >= 0 && size >= 0 && size <= budget.bytes);
    budget.bytes -= size;
    const auto bytes = transfer::readBounded(path, size);
    const core::DocumentReadLimits bounds{500000, 256, limits.entries, budget.labels, limits.pageLabels};
    try {
        return core::LabelPlusDocument::readFromBytes(bytes, path, &bounds).project;
    }
    catch (const std::length_error&) {
        transfer::fail(ProjectTransferService::tr("Transfer size limit exceeded."));
    }
    catch (const std::runtime_error&) {
        // A README or an incompatible TXT is not a reason to discard the images.
        return std::nullopt;
    }
}

ReviewLabelLayer match(const core::Project& project, const QString& name, const QHash<QString, int>& images)
{
    const QDir base = QFileInfo(project.filePath()).absoluteDir();
    const auto prefix = name.left(name.lastIndexOf('/') + 1);
    ReviewLabelLayer layer{name, project.groups(), {}};
    for (const auto& page : project.images()) {
        // Treat references strictly as lookup keys. Never open a path supplied by a document.
        QString relative = base.relativeFilePath(page.path);
        relative.replace('\\', '/');
        if (relative.contains(':') || relative.startsWith('/') || relative.split('/').contains(".."))
            continue;
        const auto index = images.value(key(prefix + QDir::cleanPath(relative)), -1);
        if (index < 0)
            continue;
        if (layer.pages.contains(index))
            return {}; // Two pages referring to one image cannot supply an unambiguous overlay.
        layer.pages.insert(index, page.labels);
    }
    return layer;
}
} // namespace

ReviewInventory ReviewInventory::discover(const QString& root, const QStringList& files, const TransferLimits& limits,
                                          const std::atomic_bool* cancel, bool withLabels)
{
    auto [texts, images] = transfer::archiveContents(files);
    images.removeIf(history);
    checkBudget(images.size() <= limits.entries);
    ProjectCreationService::sortImageNames(images);
    ReviewInventory result{std::move(images), {}};
    if (!withLabels || texts.isEmpty() || result.images.isEmpty())
        return result;

    QHash<QString, int> indexes;
    for (int i = 0; i < result.images.size(); ++i) {
        const auto path = key(result.images.at(i));
        indexes.insert(path, indexes.contains(path) ? -1 : i);
    }
    Budget budget{limits.textBytes, limits.projectLabels};
    ProjectCreationService::sortImageNames(texts);
    for (const auto& text : texts) {
        transfer::checkCanceled(cancel);
        if (history(text))
            continue;
        const auto project = readCandidate(QDir(root).absoluteFilePath(text), limits, budget);
        if (!project)
            continue;
        for (const auto& page : project->images())
            budget.labels -= page.labels.size();
        auto layer = match(*project, text, indexes);
        if (std::ranges::any_of(layer.pages, [](const auto& labels) { return !labels.isEmpty(); }))
            result.layers.append(std::move(layer));
    }
    return result;
}
} // namespace labelqt::services
