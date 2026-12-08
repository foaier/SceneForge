#pragma once

#include "sequencevideoretime.h"
#include <QJsonValue>
#include <optional>

namespace sceneforge::project {
QJsonValue sequenceVideoRetimeJson(const std::optional<SequenceVideoRetime>& retime);
std::optional<SequenceVideoRetime> readSequenceVideoRetime(const QJsonValue& value);
} // 命名空间 sceneforge::project
