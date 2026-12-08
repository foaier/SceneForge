#pragma once
#include "sequencewindow.h"
#include <QJsonValue>
#include <optional>

namespace sceneforge::project {
QJsonValue videoWindowJson(const std::optional<SequenceVideoWindow>& window, int version);
QJsonValue audioWindowJson(const std::optional<SequenceAudioWindow>& window, int version);
// 严格拒绝未知字段、非整数和非规范有理数文本；外层编解码器统一处理异常。
std::optional<SequenceVideoWindow> readVideoWindowJson(const QJsonValue& value, int version);
std::optional<SequenceAudioWindow> readAudioWindowJson(const QJsonValue& value, int version);
}
