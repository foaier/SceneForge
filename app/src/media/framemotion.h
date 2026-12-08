#pragma once
#include <QList>
#include <QRectF>
#include <QSize>
#include <QString>
#include <array>

namespace sceneforge::media {
enum class FrameMotionKind { region, camera };
struct FrameMotionSettings {
    FrameMotionKind kind = FrameMotionKind::region;
    QRectF region{.25,.25,.5,.5};
    bool operator==(const FrameMotionSettings&) const = default;
};
struct FrameMotionObservation {
    qint64 sourceFrame = 0;
    bool located = false;
    QRectF region;
    // 从种子帧到当前帧的仿射映射：[a,b,tx,c,d,ty]，坐标均为画面比例。
    std::array<double,6> transform{1,0,0,0,1,0};
    int evidencePoints = 0;
    double confidence = 0; // 相机内点比例；CSRT 不伪造概率。
    QString reason;
    bool operator==(const FrameMotionObservation&) const = default;
};
struct FrameMotionResult {
    QList<FrameMotionObservation> observations;
    bool complete = false;
    QString algorithm;
    bool operator==(const FrameMotionResult&) const = default;
};
QString sequenceMotionAlgorithm(FrameMotionKind kind);
bool validateFrameMotionResult(const FrameMotionResult& result, const FrameMotionSettings& settings,
    QSize size, qint64 firstFrame, qint64 endFrame, QString* error);
}
