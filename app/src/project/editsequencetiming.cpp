#include "editsequencetiming.h"
#include <stdexcept>

namespace sceneforge::project {
SequenceVideoTiming captureSequenceVideoTiming(const SequenceVideoClip& clip, media::FrameRate rate)
{
    return clip.timing.value_or(SequenceVideoTiming{
        media::frameBoundary(clip.startFrame, rate), rate, sequenceVideoFrameCount(clip, rate)});
}
QPair<qint64, qint64> sequenceVideoTimingRange(const SequenceVideoTiming& timing, media::FrameRate rate)
{
    const auto end = media::shiftFrameBoundary(timing.start, timing.durationFrames, timing.durationRate);
    return {media::frameAtBoundary(timing.start, rate), media::frameAtBoundary(end, rate)};
}
bool validSequenceVideoTiming(const SequenceVideoClip& clip, media::FrameRate rate)
{
    if (!clip.timing) return true;
    try {
        const auto& timing = *clip.timing;
        const media::FrameTime clock(timing.durationRate);
        if (clock.rate() != timing.durationRate || timing.durationFrames <= 0
            || timing.durationFrames > clock.maximumFrame() || !media::validFrameBoundary(timing.start)) return false;
        const auto natural = naturalSequenceVideoFrames(clip, timing.durationRate);
        if (timing.durationFrames < natural - 1 || timing.durationFrames > natural + 1) return false;
        const auto range = sequenceVideoTimingRange(timing, rate);
        return range.first == clip.startFrame && range.second - range.first == sequenceVideoFrameCount(clip, rate);
    } catch (const std::exception&) { return false; }
}
void moveSequenceVideoTiming(SequenceVideoClip* clip, qint64 previousStart, media::FrameRate rate)
{
    if (clip->timing) clip->timing->start = media::shiftFrameBoundary(clip->timing->start, clip->startFrame - previousStart, rate);
    if (clip->window) {
        const auto shift = clip->startFrame - previousStart;
        clip->window->origin.start = media::shiftFrameBoundary(clip->window->origin.start, shift, rate);
        clip->window->first = media::shiftFrameBoundary(clip->window->first, shift, rate);
        clip->window->last = media::shiftFrameBoundary(clip->window->last, shift, rate);
    }
}
} // 命名空间 sceneforge::project
