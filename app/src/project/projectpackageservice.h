#pragma once

#include "projectinfo.h"

#include <QString>

namespace sceneforge::project {

struct ProjectPackageContents final {
    // 以下选项决定资料包快照中保留的内容类别。
    bool storyAndScript = true;
    bool creativeBible = true;
    bool storyboard = true;
    bool visualReferences = true;
    bool versions = true;
    bool media = true;
};

class ProjectPackageService final {
public:
    static bool createPackage(const ProjectInfo& project,
                              const QString& packagePath,
                              bool includeMedia,
                              QString* errorMessage,
                              bool includePersistentFiles = false);
    static bool createPackage(const ProjectInfo& project,
                              const QString& packagePath,
                              const ProjectPackageContents& contents,
                              QString* errorMessage);
    static bool restorePackage(const QString& packagePath,
                               const QString& libraryRoot,
                               ProjectInfo* restoredProject,
                               QString* errorMessage,
                               const QString& restoredName = QString(),
                               QString* contentsNotice = nullptr);
};

} // 命名空间 sceneforge::project
