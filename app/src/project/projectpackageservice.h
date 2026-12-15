#pragma once

#include "projectinfo.h"

#include <QString>
#include <QStringList>
#include <functional>

namespace sceneforge::project {

struct ProjectPackageControl;

struct ProjectPackageContents final {
    // 以下选项决定资料包快照中保留的内容类别。
    bool storyAndScript = true;
    bool creativeBible = true;
    bool storyboard = true;
    bool visualReferences = true;
    bool versions = true;
    bool media = true;
    // 限定到明确选择的语言。false 保持旧调用的“全部语言”行为。
    bool restrictLanguages = false;
    QStringList languages;
};

class ProjectPackageService final {
public:
    static bool createPackage(const ProjectInfo& project,
                              const QString& packagePath,
                              bool includeMedia,
                              QString* errorMessage,
                              bool includePersistentFiles = false,
                              const ProjectPackageControl* control = nullptr,
                              const std::function<bool(QString*)>& validateBeforePublish = {});
    static bool createPackage(const ProjectInfo& project,
                              const QString& packagePath,
                              const ProjectPackageContents& contents,
                              QString* errorMessage,
                              const QString& expectedToken = {},
                              const ProjectPackageControl* control = nullptr);
    static bool restorePackage(const QString& packagePath,
                               const QString& libraryRoot,
                               ProjectInfo* restoredProject,
                               QString* errorMessage,
                               const QString& restoredName = QString(),
                               QString* contentsNotice = nullptr,
                               const QString& expectedManifestDigest = {},
                               const QString& restoredId = {},
                               const ProjectPackageControl* control = nullptr,
                               bool resetArchive = false);
};

} // 命名空间 sceneforge::project
