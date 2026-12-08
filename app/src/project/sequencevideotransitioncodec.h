#pragma once

#include "sequencevideotransition.h"
#include <QJsonArray>
#include <QList>

namespace sceneforge::project {

QJsonArray sequenceVideoTransitionsJson(const QList<SequenceVideoTransition>& transitions);
// 边界使用十进制整数字符串，避免 JSON 数值或脚本 Number 丢失精度；拒绝额外字段和隐式类型转换。
QList<SequenceVideoTransition> readSequenceVideoTransitions(const QJsonValue& value);

} // 命名空间 sceneforge::project
