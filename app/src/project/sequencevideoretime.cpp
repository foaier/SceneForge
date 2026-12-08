#include "sequencevideoretime.h"
#include "editsequence.h"

namespace sceneforge::project {

bool validSequenceVideoRetime(const SequenceVideoClip& clip)
{
    if (!clip.retime) return true;
    const auto& value = *clip.retime;
    if (!clip.window || clip.timelineFrames <= 0 || !media::validPlaybackSpeed(value.speed)) return false;
    if (value.freezeFrame >= 0) return value.freezeFrame >= clip.sourceIn && value.freezeFrame < clip.sourceOut
        && value.speed == media::PlaybackSpeed{} && !value.reverse;
    return value.freezeFrame == -1 && (value.reverse || value.speed != media::PlaybackSpeed{});
}

qint64 naturalSequenceVideoFrames(const SequenceVideoClip& clip, media::FrameRate rate)
{
    const auto speed = clip.retime ? clip.retime->speed : media::PlaybackSpeed{};
    return media::mapRetimedFrame(clip.sourceOut - clip.sourceIn, clip.sourceRate, rate,
        {speed.denominator, speed.numerator}, media::FrameRounding::Up);
}

} // 命名空间 sceneforge::project
