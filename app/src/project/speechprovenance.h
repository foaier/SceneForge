#pragma once
#include <QVariantMap>

namespace sceneforge::project {
// 生成来源独立于用户可编辑的说明，缺失时表示旧录音或外部导入。
bool validateSpeechProvenance(const QVariantMap& value, QString* error);
}
