#pragma once
#include "sequencevideoeffect.h"
#include <QJsonArray>

namespace sceneforge::project {
QJsonArray sequenceVideoEffectsJson(const QList<SequenceVideoEffect>& effects);
// 仅解析严格字段；调用方还须使用原素材帧数完成语义校验。
QList<SequenceVideoEffect> readSequenceVideoEffects(const QJsonValue& value);
} // 命名空间 sceneforge::project
