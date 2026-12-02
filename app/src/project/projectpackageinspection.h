#pragma once

#include "projectpackageservice.h"

#include <QJsonArray>
#include <QVariantMap>
#include <functional>

namespace sceneforge::project {

// 只读检查资料包范围；不创建输出、不下载外部引用、不修改作品。
QVariantMap inspectProjectPackage(const ProjectInfo& project,
                                  const ProjectPackageContents& contents,
                                  QString* error,
                                  const std::function<bool()>& cancelled = {},
                                  const std::function<void(const QString&, int)>& progress = {});
bool inspectPackageSources(const QString& root, bool includeMedia,
                           QJsonArray* sources, QString* error,
                           const std::function<bool()>& cancelled = {});
QStringList packageSourceWarnings(const QJsonArray& sources);
bool inspectPackageVisualSources(const QString& root, bool includeMedia,
    QJsonArray* sources, QString* error, const std::function<bool()>& cancelled = {});

} // 命名空间 sceneforge::project
