#pragma once
#include "sequencemulticamgroup.h"
#include <QJsonArray>
#include <optional>

namespace sceneforge::project {
QJsonArray sequenceMulticamJson(const QList<SequenceMulticamGroup>& groups);
QList<SequenceMulticamGroup> readSequenceMulticam(const QJsonValue& value);
QJsonValue sequenceMulticamOriginJson(const std::optional<SequenceMulticamOrigin>& origin);
std::optional<SequenceMulticamOrigin> readSequenceMulticamOrigin(const QJsonValue& value);
}
