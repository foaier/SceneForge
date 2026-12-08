#pragma once
#include "sequencevideomask.h"
#include <QJsonObject>

namespace sceneforge::project {
QJsonObject sequenceVideoMaskJson(const SequenceVideoMask& mask);
// 严格解析字段与资源上限；调用方仍须按效果的原素材范围完成语义校验。
SequenceVideoMask readSequenceVideoMask(const QJsonValue& value);
}
