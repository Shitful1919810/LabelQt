#pragma once

#include <expected>
#include <optional>

#include <QString>

namespace labelqt::services {

class SecretStore final {
public:
    static QString defaultService();
    static std::expected<std::optional<QString>, QString> tryReadText(const QString& service, const QString& account);
    static std::expected<void, QString> tryWriteText(const QString& service, const QString& account,
                                                     const QString& value);
};

} // namespace labelqt::services
