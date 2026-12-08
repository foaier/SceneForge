#pragma once
#include "sequencemotiontrack.h"
#include <QJsonObject>
namespace sceneforge::project {
QJsonObject sequenceMotionTrackJson(const SequenceMotionTrack& track);
SequenceMotionTrack readSequenceMotionTrack(const QJsonValue& value);
}
