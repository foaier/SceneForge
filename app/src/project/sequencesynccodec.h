#pragma once
#include "sequencesyncgroup.h"
#include <QJsonArray>

namespace sceneforge::project {
QJsonArray sequenceSyncJson(const QList<SequenceSyncGroup>& groups);
QList<SequenceSyncGroup> readSequenceSyncJson(const QJsonValue& value);
}
