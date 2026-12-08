#pragma once
#include "sequencemotiontrack.h"
#include <QPolygonF>

namespace sceneforge::project {
using MotionMatrix = std::array<double,6>;
struct StabilizationSettings {
    QString mode = "smooth";
    int radius = 12;
    double strength = 1, zoom = 1, offsetX = 0, offsetY = 0, rotation = 0;
};
bool sequenceStabilizationMatrix(const SequenceMotionTrack& track, qint64 frame, const StabilizationSettings& settings,
    MotionMatrix* output, QString* error);
bool sequenceTrackedContours(const SequenceMotionTrack& track, qint64 frame, const QList<QPolygonF>& contours,
    QPointF offset, QPointF scale, QList<QPolygonF>* output, QString* error);
}
