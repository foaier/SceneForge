#pragma once
#include "sequencesubtitlestyle.h"
#include <QJsonObject>

namespace sceneforge::project {
QJsonObject sequenceSubtitleStyleJson(const SequenceSubtitleStyle& style);
// 严格解码；缺失、额外字段或非法参数均抛出异常，调用方保持旧数据。
SequenceSubtitleStyle readSequenceSubtitleStyle(const QJsonValue& value);
}
