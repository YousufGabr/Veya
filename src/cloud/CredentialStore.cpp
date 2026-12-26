#include "CredentialStore.h"
#include "Branding.h"
#include <QCoreApplication>
#include <QFileInfo>

#include <windows.h>
#include <wincred.h>

namespace wb {

bool CredentialStore::detectPortableMode() {
    const QString appDir = QCoreApplication::applicationDirPath();
    if (appDir.isEmpty()) return false;
    return QFileInfo::exists(appDir + QStringLiteral("/portable.ini"));
}

QString CredentialStore::defaultTargetName() {
    return QStringLiteral(WB_APP_ID "/cloud_refresh_token");
}

CredentialStore::CredentialStore(QString targetName, std::optional<bool> portableOverride)
    : m_targetName(targetName.isEmpty() ? defaultTargetName() : std::move(targetName))
    , m_portable(portableOverride.value_or(detectPortableMode())) {}

bool CredentialStore::writeToken(const QString& token) {
    if (m_portable) {
        m_memoryToken = token;
        return true;
    }

    const QByteArray utf8 = token.toUtf8();
    if (utf8.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        return false;
    }

    std::wstring target = m_targetName.toStdWString();
    std::wstring user = L"refresh_token";

    CREDENTIALW cred{};
    cred.Type = CRED_TYPE_GENERIC;
    cred.TargetName = target.data();
    cred.UserName = user.data();
    cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
    cred.CredentialBlobSize = static_cast<DWORD>(utf8.size());
    cred.CredentialBlob = reinterpret_cast<LPBYTE>(const_cast<char*>(utf8.constData()));

    return CredWriteW(&cred, 0) == TRUE;
}

std::optional<QString> CredentialStore::readToken() const {
    if (m_portable) {
        return m_memoryToken;
    }

    const std::wstring target = m_targetName.toStdWString();
    PCREDENTIALW rawCred = nullptr;
    if (CredReadW(target.c_str(), CRED_TYPE_GENERIC, 0, &rawCred) != TRUE || rawCred == nullptr) {
        return std::nullopt;
    }

    QString result;
    if (rawCred->CredentialBlob != nullptr && rawCred->CredentialBlobSize > 0) {
        result = QString::fromUtf8(reinterpret_cast<const char*>(rawCred->CredentialBlob),
                                   static_cast<qsizetype>(rawCred->CredentialBlobSize));
    }
    CredFree(rawCred);
    return result;
}

bool CredentialStore::deleteToken() {
    if (m_portable) {
        m_memoryToken.reset();
        return true;
    }

    const std::wstring target = m_targetName.toStdWString();
    if (CredDeleteW(target.c_str(), CRED_TYPE_GENERIC, 0) == TRUE) {
        return true;
    }
    return GetLastError() == ERROR_NOT_FOUND;
}

}  // namespace wb
