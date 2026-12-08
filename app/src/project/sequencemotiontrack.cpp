#include "sequencemotiontrack.h"
#include <algorithm>

namespace sceneforge::project {
bool validateSequenceMotionTrack(const SequenceMotionTrack& track, qint64 sourceFrames, QString* error)
{
    if (error) error->clear();
    if (sourceFrames < 1 || sourceFrames > 86400LL * 240 || track.endFrame > sourceFrames || track.inputDigest.size() != 64
        || !std::all_of(track.inputDigest.cbegin(),track.inputDigest.cend(),[](QChar c) { return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f'); })) {
        if (error) *error = QStringLiteral("运动轨迹的原素材范围或输入依据无效。"); return false;
    }
    return media::validateFrameMotionResult(track.result,track.settings,track.analysisSize,track.firstFrame,track.endFrame,error);
}
const media::FrameMotionObservation* sequenceMotionObservation(const SequenceMotionTrack& track, qint64 frame)
{
    if (frame < track.firstFrame || frame >= track.endFrame) return nullptr;
    const auto index = frame - track.firstFrame;
    if (index >= track.result.observations.size()) return nullptr;
    const auto& result = track.result.observations[index];
    return result.located && result.sourceFrame == frame ? &result : nullptr;
}
}
