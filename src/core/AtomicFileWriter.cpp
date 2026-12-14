#include "core/AtomicFileWriter.h"

#include <QCoreApplication>
#include <QDir>
#include <QFileInfo>
#include <QSaveFile>
#include <QTemporaryFile>

namespace labelqt::core {

namespace {
AtomicFileWriter::StreamWriter writeBytes(const QByteArray& bytes)
{
    return [bytes](QIODevice& stream) -> std::expected<void, QString> {
        if (stream.write(bytes) != bytes.size())
            return std::unexpected(stream.errorString());
        return {};
    };
}
} // namespace

std::expected<void, QString> AtomicFileWriter::write(const QString& path, const QByteArray& bytes)
{
    return streamReplace(path, writeBytes(bytes));
}

std::expected<void, QString> AtomicFileWriter::streamReplace(const QString& path, const StreamWriter& write)
{
    const QFileInfo info(path);
    if (info.exists() && !info.isFile()) {
        return std::unexpected(QCoreApplication::translate("AtomicFileWriter", "Not a regular file: %1").arg(path));
    }

    QSaveFile file(path);
    file.setDirectWriteFallback(false);
    if (!file.open(QIODevice::WriteOnly)) {
        return std::unexpected(file.errorString());
    }
    if (auto result = write(file); !result)
        return result;
    if (!file.commit()) {
        return std::unexpected(file.errorString());
    }
    return {};
}

std::expected<void, QString> AtomicFileWriter::writeNew(const QString& path, const QByteArray& bytes)
{
    return streamNew(path, writeBytes(bytes), {});
}

std::expected<void, QString> AtomicFileWriter::streamNew(const QString& path, const StreamWriter& write,
                                                         const std::function<bool()>& canceled)
{
    QTemporaryFile temporary(QFileInfo(path).dir().filePath(QStringLiteral(".labelqt-copy-XXXXXX")));
    if (!temporary.open())
        return std::unexpected(temporary.errorString());
    if (auto ok = write(temporary); !ok)
        return ok;
    if (temporary.error() != QFileDevice::NoError || !temporary.flush())
        return std::unexpected(temporary.errorString());
    temporary.close();
    if (canceled && canceled())
        return std::unexpected(QString{});
    // A same-directory temporary file must never replace a destination created during rendering.
    if (!temporary.rename(path))
        return std::unexpected(temporary.errorString());
    temporary.setAutoRemove(false);
    return {};
}

} // namespace labelqt::core
