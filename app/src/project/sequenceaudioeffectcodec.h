#pragma once

#include "sequenceaudioeffect.h"
#include <QJsonArray>
#include <QJsonValue>

namespace sceneforge::project {
QJsonArray sequenceAudioEffectsJson(const QList<SequenceAudioEffect>& effects);
QList<SequenceAudioEffect> readSequenceAudioEffects(const QJsonValue& value, int sourceFormatVersion = 29);
}
