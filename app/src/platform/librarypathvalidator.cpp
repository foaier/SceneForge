#include "librarypathvalidator.h"

#include <QDir>
#include <QFileInfo>
#include <QStorageInfo>

#include <string>

#ifdef Q_OS_WIN
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

namespace sceneforge::platform {

bool validateLibraryPath(const QString& path, QString* errorMessage)
{
    if (path.trimmed().isEmpty()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("请选择作品资料库目录。");
        }
        return false;
    }

    QFileInfo candidate(QDir::cleanPath(QFileInfo(path).absoluteFilePath()));
    while (!candidate.exists()) {
        const QString parentPath = candidate.absolutePath();
        if (parentPath == candidate.filePath()) {
            if (errorMessage != nullptr) {
                *errorMessage = QStringLiteral("无法确定资料库所在磁盘。");
            }
            return false;
        }
        candidate.setFile(parentPath);
    }

    const QStorageInfo storage(candidate.absoluteFilePath());
    if (!storage.isValid() || !storage.isReady()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("资料库所在磁盘当前不可访问。");
        }
        return false;
    }

#ifdef Q_OS_WIN
    const std::wstring rootPath = QDir::toNativeSeparators(storage.rootPath()).toStdWString();
    const UINT driveType = GetDriveTypeW(rootPath.c_str());
    if (driveType != DRIVE_FIXED) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("首阶段仅支持本机固定磁盘；网络盘和可移动磁盘暂不支持。");
        }
        return false;
    }

    if (storage.fileSystemType().compare("NTFS", Qt::CaseInsensitive) != 0) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("首阶段仅支持已验证的本机 NTFS 资料库目录。");
        }
        return false;
    }
#else
    if (errorMessage != nullptr) {
        *errorMessage = QStringLiteral("此平台的作品资料库存储尚未通过验证。");
    }
    return false;
#endif

    if (storage.isReadOnly()) {
        if (errorMessage != nullptr) {
            *errorMessage = QStringLiteral("资料库所在磁盘为只读状态。");
        }
        return false;
    }

    return true;
}

} // 命名空间 sceneforge::platform
