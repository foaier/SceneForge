#pragma once

#include <QString>
#include <QStringList>

namespace sceneforge::project::scriptcatalog {

// 统一校验剧本语义块类型。
QStringList blockTypes();
bool isBlockType(const QString& blockType);
QStringList versionTypes();
bool isVersionType(const QString& versionType);
QStringList versionStatuses();
bool isVersionStatus(const QString& status);

} // namespace sceneforge::project::scriptcatalog
