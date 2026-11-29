#include "windowscredentialstore.h"

#include <QByteArray>
#if defined(Q_OS_WIN)
#include <windows.h>
#include <wincred.h>
#endif

namespace sceneforge::platform {

QString WindowsCredentialStore::targetName(const QString& profileId)
{
    return QStringLiteral("SceneForge/Ai/") + profileId;
}

bool WindowsCredentialStore::store(const QString& profileId,
                                   const QString& secret,
                                   QString* errorMessage)
{
#if defined(Q_OS_WIN)
    if (profileId.trimmed().isEmpty() || secret.isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("服务标识和凭据不能为空。");
        }
        return false;
    }

    QByteArray secretBytes = secret.toUtf8();
    if (secretBytes.size() > CRED_MAX_CREDENTIAL_BLOB_SIZE) {
        SecureZeroMemory(secretBytes.data(), static_cast<SIZE_T>(secretBytes.size()));
        if (errorMessage) {
            *errorMessage = QStringLiteral("凭据长度超过 Windows 凭据库限制。");
        }
        return false;
    }

    const QString target = targetName(profileId);
    CREDENTIALW credential{};
    credential.Type = CRED_TYPE_GENERIC;
    credential.TargetName = const_cast<LPWSTR>(reinterpret_cast<LPCWSTR>(target.utf16()));
    credential.CredentialBlobSize = static_cast<DWORD>(secretBytes.size());
    credential.CredentialBlob = reinterpret_cast<LPBYTE>(
        const_cast<char*>(secretBytes.constData()));
    credential.Persist = CRED_PERSIST_LOCAL_MACHINE;
    credential.UserName = const_cast<LPWSTR>(L"SceneForge");

    const bool written = CredWriteW(&credential, 0) != 0;
    SecureZeroMemory(secretBytes.data(), static_cast<SIZE_T>(secretBytes.size()));
    if (written) {
        return true;
    }
    if (errorMessage) {
        *errorMessage = QStringLiteral("无法将凭据写入 Windows 凭据管理器（错误码 %1）。")
                            .arg(GetLastError());
    }
    return false;
#else
    Q_UNUSED(profileId)
    Q_UNUSED(secret)
    if (errorMessage) {
        *errorMessage = QStringLiteral("当前系统尚无可用的系统凭据库适配器。");
    }
    return false;
#endif
}

bool WindowsCredentialStore::retrieve(const QString& profileId,
                                      QString* secret,
                                      QString* errorMessage) const
{
#if defined(Q_OS_WIN)
    if (!secret || profileId.trimmed().isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("服务标识或凭据接收位置无效。");
        }
        return false;
    }

    PCREDENTIALW credential = nullptr;
    if (!CredReadW(reinterpret_cast<LPCWSTR>(targetName(profileId).utf16()),
                   CRED_TYPE_GENERIC, 0, &credential)) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("无法从 Windows 凭据管理器读取凭据（错误码 %1）。")
                                .arg(GetLastError());
        }
        return false;
    }

    QByteArray secretBytes(reinterpret_cast<const char*>(credential->CredentialBlob),
                           static_cast<qsizetype>(credential->CredentialBlobSize));
    *secret = QString::fromUtf8(secretBytes);
    SecureZeroMemory(secretBytes.data(), static_cast<SIZE_T>(secretBytes.size()));
    SecureZeroMemory(credential->CredentialBlob,
                     static_cast<SIZE_T>(credential->CredentialBlobSize));
    CredFree(credential);
    return true;
#else
    Q_UNUSED(profileId)
    Q_UNUSED(secret)
    if (errorMessage) {
        *errorMessage = QStringLiteral("当前系统尚无可用的系统凭据库适配器。");
    }
    return false;
#endif
}

bool WindowsCredentialStore::remove(const QString& profileId, QString* errorMessage)
{
#if defined(Q_OS_WIN)
    if (CredDeleteW(reinterpret_cast<LPCWSTR>(targetName(profileId).utf16()),
                    CRED_TYPE_GENERIC, 0)) {
        return true;
    }
    const DWORD error = GetLastError();
    if (error == ERROR_NOT_FOUND) {
        return true;
    }
    if (errorMessage) {
        *errorMessage = QStringLiteral("无法从 Windows 凭据管理器删除凭据（错误码 %1）。")
                            .arg(error);
    }
    return false;
#else
    Q_UNUSED(profileId)
    if (errorMessage) {
        *errorMessage = QStringLiteral("当前系统尚无可用的系统凭据库适配器。");
    }
    return false;
#endif
}

bool WindowsCredentialStore::contains(const QString& profileId) const
{
#if defined(Q_OS_WIN)
    PCREDENTIALW credential = nullptr;
    const bool exists = CredReadW(reinterpret_cast<LPCWSTR>(targetName(profileId).utf16()),
                                  CRED_TYPE_GENERIC, 0, &credential) != 0;
    if (credential) {
        SecureZeroMemory(credential->CredentialBlob,
                         static_cast<SIZE_T>(credential->CredentialBlobSize));
        CredFree(credential);
    }
    return exists;
#else
    Q_UNUSED(profileId)
    return false;
#endif
}

} // namespace sceneforge::platform
