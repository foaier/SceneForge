#pragma once
#include <QSqlDatabase>

namespace sceneforge::project {
// v29 只保存 8/16 位整数录音；升级前拒绝冲突字段，不重写既有候选及媒体关联。
// requireLegacySamples=false 用于 v30→v31，只校验既有格式及不存在后续生成字段。
bool validateLegacyAudioFormats(const QSqlDatabase& database, QString* error, bool requireLegacySamples = true);
}
