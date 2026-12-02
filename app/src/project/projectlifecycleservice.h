#pragma once

#include "projectinfo.h"
#include "../platform/trash.h"

#include <QVariantMap>

namespace sceneforge::project {

struct ProjectPackageControl;

// 处理已关闭作品的复制、归档及经过范围确认的回收站移除。
class ProjectLifecycleService final {
public:
    static bool duplicateProject(const QString& libraryRoot, const QString& projectPath,
                                 ProjectInfo* copy, QString* errorMessage,
                                 const ProjectPackageControl* control = nullptr,
                                 QString* cleanupWarning = nullptr);
    static bool setArchived(const QString& libraryRoot, const QString& projectPath,
                            bool archived, QString* errorMessage);
    static QVariantMap removalPreview(const QString& libraryRoot, const QString& projectPath,
                                      QString* errorMessage, const ProjectPackageControl* control = nullptr);
    static bool backupBeforeRemoval(const QString& libraryRoot, const QVariantMap& preview,
                                    const QString& parentDirectory, QString* packagePath,
                                    QString* errorMessage, const ProjectPackageControl* control = nullptr);
    static bool removeProject(const QString& libraryRoot, const QVariantMap& preview,
                              QString* errorMessage, const ProjectPackageControl* control = nullptr,
                              const platform::TrashOperation& operation = {});
};

} // 命名空间 sceneforge::project
