// Stores the cloud OAuth refresh token in Windows Credential Manager (or memory-only in portable mode).
#pragma once
#include <QString>
#include <optional>

namespace wb {

class CredentialStore {
public:
    explicit CredentialStore(QString targetName = {}, std::optional<bool> portableOverride = std::nullopt);

    static bool detectPortableMode();
    static QString defaultTargetName();

    bool isPortable() const { return m_portable; }
    QString targetName() const { return m_targetName; }

    bool writeToken(const QString& token);
    std::optional<QString> readToken() const;
    bool deleteToken();

private:
    QString m_targetName;
    bool m_portable = false;
    std::optional<QString> m_memoryToken;
};

}  // namespace wb
