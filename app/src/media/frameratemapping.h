#pragma once

#include "frametime.h"

namespace sceneforge::media {

enum class FrameRounding { Down, Nearest, Up };

// 映射同一实际时刻的帧坐标，不改变素材播放速度。Nearest 恰好半帧时取较大帧号。
// 允许端点落在目标的最后一个不完整帧之后；序列保存时仍检查 24 小时上限。
std::int64_t mapFramePosition(std::int64_t frame, FrameRate from, FrameRate to,
                             FrameRounding rounding);

} // 命名空间 sceneforge::media
