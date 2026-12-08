#pragma once
#include "sequenceproductionrecord.h"
#include <QJsonArray>

namespace sceneforge::project {
QJsonArray sequenceProductionJson(const QList<SequenceProductionRecord>& records);
// 调用者负责统一捕获格式异常；失败不留下部分解析结果。
QList<SequenceProductionRecord> readSequenceProduction(const QJsonArray& values);
} // 命名空间 sceneforge::project
