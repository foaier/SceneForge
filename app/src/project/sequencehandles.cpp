#include "sequencehandles.h"
#include "sequencegraphictiming.h"
#include <stdexcept>

namespace sceneforge::project {
namespace {
void validRange(SequenceClipRange range)
{
    if (range.last <= range.first) throw std::invalid_argument("裁剪后的片段不能为空；删除请使用删除操作。");
}
template<class Clip> Clip slip(const Clip& clip, qint64 delta, media::FrameRate rate)
{
    const auto range = sequenceClipRange(clip, rate);
    auto result = trimSequenceClip(clip, {range.first + delta, range.last + delta}, rate);
    positionSequenceClip(&result, range.first, rate); return result;
}
}
SequenceVideoClip trimSequenceClip(const SequenceVideoClip& clip, SequenceClipRange range, media::FrameRate rate)
{
    validRange(range); const auto before = sequenceClipRange(clip, rate);
    if (range.first == before.first && range.last == before.last) return clip;
    auto window = captureSequenceVideoWindow(clip, rate);
    if (range.first != before.first) window.first = media::frameBoundary(range.first, rate);
    if (range.last != before.last) window.last = media::frameBoundary(range.last, rate);
    const auto end = media::shiftFrameBoundary(window.origin.start, window.origin.durationFrames, window.origin.durationRate);
    if (media::subtractFrameBoundaries(window.first, window.origin.start).numerator < 0
        || media::subtractFrameBoundaries(window.last, end).numerator > 0) window.sourceHandles = true;
    auto result = clip; setSequenceVideoWindow(&result, window, rate); return result;
}
SequenceAudioClip trimSequenceClip(const SequenceAudioClip& clip, SequenceClipRange range, media::FrameRate rate)
{
    validRange(range); const auto before = sequenceClipRange(clip, rate);
    if (range.first == before.first && range.last == before.last) return clip;
    auto window = clip.window.value_or(SequenceAudioWindow{0, sequenceAudioSampleCount(clip)});
    window.first += range.first - before.first; window.last += range.last - before.last;
    if (window.first < 0 || window.last > media::FrameTime::resampledLength(clip.sourceOut - clip.sourceIn, clip.sourceSampleRate, 48000))
        window.sourceHandles = true;
    auto result = clip; result.window = window; result.startSample = range.first; return result;
}
SequenceGraphicClip trimSequenceClip(const SequenceGraphicClip& clip, SequenceClipRange range, media::FrameRate rate)
{
    validRange(range); const auto before = sequenceClipRange(clip, rate); auto result = clip;
    trimSequenceGraphic(&result, range.first != before.first ? media::frameBoundary(range.first, rate) : clip.start,
        range.last != before.last ? media::frameBoundary(range.last, rate) : clip.end);
    return result;
}
SequenceVideoClip slipSequenceClip(const SequenceVideoClip& clip, qint64 delta, media::FrameRate rate)
{ return slip(clip, delta, rate); }
SequenceAudioClip slipSequenceClip(const SequenceAudioClip& clip, qint64 delta, media::FrameRate rate)
{ return slip(clip, delta, rate); }
SequenceGraphicClip slipSequenceClip(const SequenceGraphicClip& clip, qint64 delta, media::FrameRate rate)
{
    if (!clip.animation) throw std::invalid_argument("静态图片、标题和图形没有可滑移的源时间；可使用滑动来调整其位置。");
    return slip(clip,delta,rate);
}
}
