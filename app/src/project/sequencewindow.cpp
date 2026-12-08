#include "sequencewindow.h"
#include "editsequence.h"
#include "editsequencetiming.h"
#include <algorithm>
#include <stdexcept>

namespace sceneforge::project {
namespace {
qint64 sourcePosition(const SequenceVideoClip& clip, media::FrameRate rate, qint64 relativeFrame)
{
    const auto offset = clip.window ? clip.startFrame - media::frameAtBoundary(clip.window->origin.start, rate) : 0;
    const auto position = offset + relativeFrame;
    if (clip.retime && clip.retime->freezeFrame >= 0) return clip.retime->freezeFrame;
    const auto mapped = media::mapRetimedFrame(position, rate, clip.sourceRate,
        clip.retime ? clip.retime->speed : media::PlaybackSpeed{}, media::FrameRounding::Down);
    const auto native = clip.retime && clip.retime->reverse ? clip.sourceOut - 1 - mapped : clip.sourceIn + mapped;
    return clip.window && clip.window->sourceHandles ? native : std::clamp<qint64>(native, clip.sourceIn, clip.sourceOut - 1);
}
}
SequenceVideoWindow captureSequenceVideoWindow(const SequenceVideoClip& clip, media::FrameRate rate)
{
    if (clip.window) return *clip.window;
    const auto timing = captureSequenceVideoTiming(clip, rate);
    return {timing, timing.start, media::shiftFrameBoundary(timing.start, timing.durationFrames, timing.durationRate)};
}
void setSequenceVideoWindow(SequenceVideoClip* clip, const SequenceVideoWindow& window, media::FrameRate rate)
{
    clip->window = window; clip->timing.reset();
    clip->startFrame = media::frameAtBoundary(window.first, rate);
    clip->timelineFrames = media::frameAtBoundary(window.last, rate) - clip->startFrame;
}
bool validSequenceVideoWindow(const SequenceVideoClip& clip, media::FrameRate rate)
{
    if (!clip.window) return true;
    try {
        const auto& w = *clip.window; const media::FrameTime clock(w.origin.durationRate);
        if (clip.timing || clock.rate() != w.origin.durationRate || w.origin.durationFrames <= 0
            || w.origin.durationFrames > clock.maximumFrame() || !media::validFrameBoundary(w.origin.start)
            || !media::validFrameBoundary(w.first) || !media::validFrameBoundary(w.last)
            || w.first.numerator < 0 || w.last.numerator <= 0) return false;
        const auto natural = naturalSequenceVideoFrames(clip, w.origin.durationRate);
        if (!(clip.retime && clip.retime->freezeFrame >= 0)
            && (w.origin.durationFrames < natural - 1 || w.origin.durationFrames > natural + 1)) return false;
        const auto first = media::subtractFrameBoundaries(w.first, w.origin.start);
        const auto last = media::subtractFrameBoundaries(w.last, w.origin.start);
        const auto duration = media::frameBoundary(w.origin.durationFrames, w.origin.durationRate);
        if (media::subtractFrameBoundaries(last, first).numerator <= 0) return false;
        if (!w.sourceHandles && (first.numerator < 0 || media::subtractFrameBoundaries(duration, last).numerator < 0)) return false;
        if (clip.startFrame != media::frameAtBoundary(w.first, rate) || clip.timelineFrames <= 0
            || clip.timelineFrames != media::frameAtBoundary(w.last, rate) - clip.startFrame) return false;
        const auto firstSource = sourcePosition(clip, rate, 0), lastSource = sourcePosition(clip, rate, clip.timelineFrames - 1);
        return std::min(firstSource, lastSource) >= 0 && std::max(firstSource, lastSource) < clip.sourceFrameCount;
    } catch (const std::exception&) { return false; }
}
bool validSequenceAudioWindow(const SequenceAudioClip& clip)
{
    if (!clip.window) return true;
    const auto& w = *clip.window;
    if (w.first < -86400LL * 48000 || w.last > 86400LL * 48000 || w.last <= w.first) return false;
    if (w.sourceHandles) return clip.sourceSampleRate >= 8000 && clip.sourceSampleRate <= 192000
        && clip.sourceIn * 48000 + w.first * clip.sourceSampleRate >= 0
        && clip.sourceIn * 48000 + (w.last - 1) * clip.sourceSampleRate < clip.sourceSampleCount * 48000;
    return w.first >= 0 && w.last <= media::FrameTime::resampledLength(clip.sourceOut - clip.sourceIn, clip.sourceSampleRate, 48000);
}
qint64 sequenceAudioSampleCount(const SequenceAudioClip& clip)
{
    return clip.window ? clip.window->last - clip.window->first
        : media::FrameTime::resampledLength(clip.sourceOut - clip.sourceIn, clip.sourceSampleRate, 48000);
}
qint64 sequenceVideoSourcePosition(const SequenceVideoClip& clip, media::FrameRate rate, qint64 relativeFrame)
{
    if (relativeFrame < 0 || relativeFrame >= sequenceVideoFrameCount(clip, rate)) throw std::out_of_range("video window position");
    // 使用原整体的量化起点；切点两侧不会各自重新开始换帧率取样。
    return sourcePosition(clip, rate, relativeFrame);
}
}
