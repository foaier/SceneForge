#pragma once
#include "editsequence.h"

namespace sceneforge::project {
// 锚点决定换帧率后的起止边界；抛出的范围错误由编辑事务转换为失败且保留原数据。
SequenceVideoTiming captureSequenceVideoTiming(const SequenceVideoClip& clip, media::FrameRate rate);
QPair<qint64, qint64> sequenceVideoTimingRange(const SequenceVideoTiming& timing, media::FrameRate rate);
bool validSequenceVideoTiming(const SequenceVideoClip& clip, media::FrameRate rate);
void moveSequenceVideoTiming(SequenceVideoClip* clip, qint64 previousStart, media::FrameRate rate);
} // 命名空间 sceneforge::project
