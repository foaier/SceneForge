#pragma once
#include "editsequence.h"

namespace sceneforge::project {
struct SequenceClipRange { qint64 first = 0, last = 0; };
// 画面／图形采用当前序列帧，声音采用 48 kHz 序列采样；区间包含入点、不包含出点。
SequenceClipRange sequenceClipRange(const SequenceVideoClip& clip, media::FrameRate rate);
SequenceClipRange sequenceClipRange(const SequenceAudioClip& clip, media::FrameRate rate);
SequenceClipRange sequenceClipRange(const SequenceGraphicClip& clip, media::FrameRate rate);
// 截取保留原取样基准和未改变的精确边界，移动保持已有取样相位。
SequenceVideoClip sliceSequenceClip(const SequenceVideoClip& clip, SequenceClipRange range, media::FrameRate rate);
SequenceAudioClip sliceSequenceClip(const SequenceAudioClip& clip, SequenceClipRange range, media::FrameRate rate);
SequenceGraphicClip sliceSequenceClip(const SequenceGraphicClip& clip, SequenceClipRange range, media::FrameRate rate);
void positionSequenceClip(SequenceVideoClip* clip, qint64 first, media::FrameRate rate);
void positionSequenceClip(SequenceAudioClip* clip, qint64 first, media::FrameRate rate);
void positionSequenceClip(SequenceGraphicClip* clip, qint64 first, media::FrameRate rate);
// 显式复制按当前编辑网格定位，保留来源精确边界；新身份由操作计划分配。
SequenceVideoClip copySequenceClipRange(const SequenceVideoClip& clip, SequenceClipRange range, qint64 first, media::FrameRate rate);
SequenceAudioClip copySequenceClipRange(const SequenceAudioClip& clip, SequenceClipRange range, qint64 first, media::FrameRate rate);
SequenceGraphicClip copySequenceClipRange(const SequenceGraphicClip& clip, SequenceClipRange range, qint64 first, media::FrameRate rate);
}
