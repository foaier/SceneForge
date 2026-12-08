#pragma once
#include "../media/frameboundary.h"
#include <QString>

namespace sceneforge::project {
// 位置相对本版本零点，独立于片段；换帧率保留精确秒数，显示时才对齐到帧。
struct SequenceAnnotation {
    QString id, kind, title, body;
    media::FrameBoundary position;
    bool completed = false;
    bool operator==(const SequenceAnnotation&) const = default;
};
} // 命名空间 sceneforge::project
