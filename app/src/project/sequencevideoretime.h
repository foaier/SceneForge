#pragma once

#include "../media/retimedframe.h"
#include <QtGlobal>

namespace sceneforge::project {

// 时间重映射与画面效果分离；效果仍使用映射后的原素材帧号。
struct SequenceVideoRetime {
    media::PlaybackSpeed speed;
    bool reverse = false;
    qint64 freezeFrame = -1;
    bool operator==(const SequenceVideoRetime&) const = default;
};
struct SequenceVideoClip;
bool validSequenceVideoRetime(const SequenceVideoClip& clip);
qint64 naturalSequenceVideoFrames(const SequenceVideoClip& clip, media::FrameRate rate);

} // 命名空间 sceneforge::project
