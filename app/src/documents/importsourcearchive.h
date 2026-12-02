#pragma once

#include "documentimport.h"

namespace sceneforge::documents {

// 确认前把快照复制到作品内；失败不改变源文件或覆盖既有原件。
bool archiveImportSource(const QString& projectPath, const ScriptImport& input,
                         QString* relativePath, QString* error);
QString verifiedImportSource(const QString& projectPath, const ImportRecord& record);
// 重新提供的文件须与记录摘要一致；只补回缺失副本，不替换不同内容。
bool restoreImportSource(const QString& projectPath, const ImportRecord& record,
                         const QString& sourcePath, QString* error);

} // 命名空间 sceneforge::documents
