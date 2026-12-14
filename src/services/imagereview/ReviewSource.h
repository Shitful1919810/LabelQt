#pragma once
#include "ReviewInventory.h"
#include "core/Project.h"
#include <QCoreApplication>
#include <QSize>
#include <atomic>
#include <expected>
#include <memory>

class QTemporaryDir;

namespace labelqt::services {

struct ReviewPage {
    static bool portableName(const QString& name);
    QString name;
    QString path;
    QByteArray digest;
    QSize size;
    // A pending desktop preview keeps its extracted file alive across source changes.
    std::shared_ptr<QTemporaryDir> storage;
};

// A local reopening hint, never a path from the portable pairing record.
struct ReviewOrigin {
    // Values are stable in last-view.json.
    enum Kind { None = 0, Project = 1, Directory = 2, Archive = 3, Files = 4, Workspace = 5, Pack = 6 };
    Kind kind{None};
    QStringList items;
    QString key() const
    {
        return items.value(0);
    }
};

struct ReviewSource {
    Q_DECLARE_TR_FUNCTIONS(ReviewSource)
public:
    using Cancel = std::shared_ptr<std::atomic_bool>;
    using Result = std::expected<ReviewSource, QString>;
    static constexpr int limit = 10000;
    static constexpr int maxPatches = 32;
    QString title;
    ReviewOrigin origin;
    QVector<ReviewLabelLayer> layers;
    QVector<ReviewPage> pages;
    int initial{};
    bool singleFile{};
    QList<ReviewOrigin> patches{};
    QStringList names() const;
    static Result files(QStringList files, const Cancel& cancel);
    static Result directory(const QString& path, const Cancel& cancel, bool withLabels = true);
    static Result fromInventory(const QString& path, ReviewInventory inventory, const Cancel& cancel,
                                const std::shared_ptr<QTemporaryDir>& storage = {});
    static Result project(const core::Project& project, int initial, const Cancel& cancel);
};
} // namespace labelqt::services
