#pragma once
#include "sequencesubtitleoverlay.h"
#include <QJsonArray>

namespace sceneforge::media {
QJsonArray sequenceSubtitleOverlaysJson(const QList<SequenceSubtitleOverlay>& overlays);
QList<SequenceSubtitleOverlay> readSequenceSubtitleOverlays(const QJsonValue& value);
}
