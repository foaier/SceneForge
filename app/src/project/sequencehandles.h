#pragma once
#include "sequencecliprange.h"

namespace sceneforge::project {
// 调整播放入出点，不移动取样原点。可恢复原件余量；最终计划统一校验实际来源及时间线边界。
SequenceVideoClip trimSequenceClip(const SequenceVideoClip& clip, SequenceClipRange range, media::FrameRate rate);
SequenceAudioClip trimSequenceClip(const SequenceAudioClip& clip, SequenceClipRange range, media::FrameRate rate);
SequenceGraphicClip trimSequenceClip(const SequenceGraphicClip& clip, SequenceClipRange range, media::FrameRate rate);
SequenceVideoClip slipSequenceClip(const SequenceVideoClip& clip, qint64 delta, media::FrameRate rate);
SequenceAudioClip slipSequenceClip(const SequenceAudioClip& clip, qint64 delta, media::FrameRate rate);
SequenceGraphicClip slipSequenceClip(const SequenceGraphicClip& clip, qint64 delta, media::FrameRate rate);
}
