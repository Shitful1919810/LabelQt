#pragma once

#include <QByteArray>
#include <QString>

#include <expected>
#include <functional>
class QIODevice;

namespace labelqt::core {

class AtomicFileWriter final {
public:
    static std::expected<void, QString> write(const QString& path, const QByteArray& bytes);
    static std::expected<void, QString> writeNew(const QString& path, const QByteArray& bytes);
    using StreamWriter = std::function<std::expected<void, QString>(QIODevice&)>;
    static std::expected<void, QString> streamReplace(const QString& path, const StreamWriter& write);
    static std::expected<void, QString> streamNew(const QString& path, const StreamWriter& write,
                                                  const std::function<bool()>& canceled);
};

} // namespace labelqt::core
