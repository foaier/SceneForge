#include "sequencecliprange.h"
#include "editsequencetiming.h"
#include "sequencegraphictiming.h"
#include <stdexcept>

namespace sceneforge::project {
namespace {
void checkRange(SequenceClipRange original, SequenceClipRange range)
{
    if (range.first < original.first || range.last > original.last || range.last <= range.first)
        throw std::invalid_argument("所选播放区间超出片段范围，不能产生空片段。");
}
}
SequenceClipRange sequenceClipRange(const SequenceVideoClip& clip, media::FrameRate rate)
{ return {clip.startFrame, clip.startFrame + sequenceVideoFrameCount(clip, rate)}; }
SequenceClipRange sequenceClipRange(const SequenceAudioClip& clip, media::FrameRate)
{ return {clip.startSample, clip.startSample + sequenceAudioSampleCount(clip)}; }
SequenceClipRange sequenceClipRange(const SequenceGraphicClip& clip, media::FrameRate rate)
{ return {media::frameAtBoundary(clip.start, rate), media::frameAtBoundary(clip.end, rate)}; }
SequenceVideoClip sliceSequenceClip(const SequenceVideoClip& clip, SequenceClipRange range, media::FrameRate rate)
{
    const auto original = sequenceClipRange(clip, rate); checkRange(original, range);
    auto result = clip;
    if (original.first == range.first && original.last == range.last) return result;
    auto window = captureSequenceVideoWindow(clip, rate);
    if (original.first != range.first) window.first = media::frameBoundary(range.first, rate);
    if (original.last != range.last) window.last = media::frameBoundary(range.last, rate);
    setSequenceVideoWindow(&result, window, rate); return result;
}
SequenceAudioClip sliceSequenceClip(const SequenceAudioClip& clip, SequenceClipRange range, media::FrameRate rate)
{
    const auto original = sequenceClipRange(clip, rate); checkRange(original, range);
    auto result = clip;
    if (original.first == range.first && original.last == range.last) return result;
    const auto offset = clip.window ? clip.window->first : 0;
    result.window = SequenceAudioWindow{offset + range.first - original.first, offset + range.last - original.first,
        clip.window && clip.window->sourceHandles};
    result.startSample = range.first; return result;
}
SequenceGraphicClip sliceSequenceClip(const SequenceGraphicClip& clip, SequenceClipRange range, media::FrameRate rate)
{
    const auto original = sequenceClipRange(clip, rate); checkRange(original, range);
    auto result = clip;
    trimSequenceGraphic(&result, original.first != range.first ? media::frameBoundary(range.first, rate) : clip.start,
        original.last != range.last ? media::frameBoundary(range.last, rate) : clip.end);
    return result;
}
void positionSequenceClip(SequenceVideoClip* clip, qint64 first, media::FrameRate rate)
{ const auto old = clip->startFrame; clip->startFrame = first; moveSequenceVideoTiming(clip, old, rate); }
void positionSequenceClip(SequenceAudioClip* clip, qint64 first, media::FrameRate)
{ clip->startSample = first; }
void positionSequenceClip(SequenceGraphicClip* clip, qint64 first, media::FrameRate rate)
{
    const auto delta = first - media::frameAtBoundary(clip->start, rate);
    clip->start = media::shiftFrameBoundary(clip->start, delta, rate);
    clip->end = media::shiftFrameBoundary(clip->end, delta, rate);
}
SequenceVideoClip copySequenceClipRange(const SequenceVideoClip& clip, SequenceClipRange range, qint64 first, media::FrameRate rate)
{ auto result = sliceSequenceClip(clip, range, rate); positionSequenceClip(&result, first, rate); return result; }
SequenceAudioClip copySequenceClipRange(const SequenceAudioClip& clip, SequenceClipRange range, qint64 first, media::FrameRate rate)
{ auto result = sliceSequenceClip(clip, range, rate); positionSequenceClip(&result, first, rate); return result; }
SequenceGraphicClip copySequenceClipRange(const SequenceGraphicClip& clip, SequenceClipRange range, qint64 first, media::FrameRate rate)
{ auto result = sliceSequenceClip(clip, range, rate); positionSequenceClip(&result, first, rate); return result; }
}
