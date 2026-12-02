#pragma once

#include <QString>
#include <QVariantMap>

namespace sceneforge::project {

struct ProjectPackageControl;

// 按清单构建恢复前的范围与目标预览；不创建目录，也不代替实际恢复时的文件校验。
QVariantMap inspectPackageRestore(const QString& packageRoot, const QString& destination,
                                  const QString& name, QString* error,
                                  const ProjectPackageControl* control = nullptr);

} // 命名空间 sceneforge::project
