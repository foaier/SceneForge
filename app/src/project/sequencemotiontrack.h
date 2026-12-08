#pragma once
#include "../media/framemotion.h"

namespace sceneforge::project {
// 保存算法证据和分析依据。手工修偏通过效果参数曲线完成，不覆盖原始观测。
struct SequenceMotionTrack {
    media::FrameMotionSettings settings;
    media::FrameMotionResult result;
    QSize analysisSize;
    qint64 firstFrame = 0, endFrame = 0;
    QString inputDigest;
    bool operator==(const SequenceMotionTrack&) const = default;
};
bool validateSequenceMotionTrack(const SequenceMotionTrack& track, qint64 sourceFrames, QString* error);
// 只有成功定位的帧可应用轨迹；丢失后不会延用最后一个位置。
const media::FrameMotionObservation* sequenceMotionObservation(const SequenceMotionTrack& track, qint64 frame);
}
