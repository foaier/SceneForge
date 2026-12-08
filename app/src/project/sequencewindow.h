#pragma once
#include "../media/frameboundary.h"
#include <QtGlobal>

namespace sceneforge::project {
// 换帧率时保留位置和时长的精确基准，不经过浮点秒往返。
struct SequenceVideoTiming {
    media::FrameBoundary start;
    media::FrameRate durationRate;
    qint64 durationFrames = 0;
    bool operator==(const SequenceVideoTiming&) const = default;
};
// 拆分只改变播放选区。两侧共用原取样时间基准，保留重复／抽取源帧的相位。
struct SequenceVideoWindow {
    SequenceVideoTiming origin;
    media::FrameBoundary first, last;
    // 高级裁剪允许读取原生入出点之外的实际素材；取样仍以原入点为基准。
    bool sourceHandles = false;
    bool operator==(const SequenceVideoWindow&) const = default;
};
// 位于原生入出点重采样结果中的 48 kHz 区间，保留原滤波边缘和取样相位。
struct SequenceAudioWindow {
    qint64 first = 0, last = 0;
    bool sourceHandles = false;
    bool operator==(const SequenceAudioWindow&) const = default;
};
struct SequenceVideoClip;
struct SequenceAudioClip;
SequenceVideoWindow captureSequenceVideoWindow(const SequenceVideoClip& clip, media::FrameRate rate);
void setSequenceVideoWindow(SequenceVideoClip* clip, const SequenceVideoWindow& window, media::FrameRate rate);
bool validSequenceVideoWindow(const SequenceVideoClip& clip, media::FrameRate rate);
bool validSequenceAudioWindow(const SequenceAudioClip& clip);
qint64 sequenceVideoSourcePosition(const SequenceVideoClip& clip, media::FrameRate rate, qint64 relativeFrame);
}
