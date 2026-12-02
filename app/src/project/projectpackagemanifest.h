#pragma once

#include <QJsonObject>
#include <QString>

namespace sceneforge::project {

struct ProjectPackageControl;

inline constexpr qint64 kMaximumPackageManifestBytes = 64 * 1024 * 1024;

struct ProjectPackageManifest final {
    QJsonObject contents;
    QString digest;
    qint64 totalBytes = 0;
};

// 只读取清单并校验结构；文件内容在恢复过程中另行核验。
bool readProjectPackageManifest(const QString& packageRoot,
                                ProjectPackageManifest* manifest, QString* error,
                                const ProjectPackageControl* control = nullptr);
bool isSafePackageRelativePath(const QString& value, QString* normalizedPath);

} // 命名空间 sceneforge::project
