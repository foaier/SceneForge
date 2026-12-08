#pragma once

#include "frameratemapping.h"

namespace sceneforge::media {

// 倍速使用约分后的分数，范围 1/16–16；分子、分母各不超过 1000。
struct PlaybackSpeed {
    int numerator = 1, denominator = 1;
    bool operator==(const PlaybackSpeed&) const = default;
};

bool validPlaybackSpeed(PlaybackSpeed speed) noexcept;
// 单次整数换算后取整，避免先换帧率再乘倍速造成重复／抽帧相位错误。
// 允许有符号位置，最多为输入帧率的 48 小时，用于裁剪后的源余量读取。
std::int64_t mapRetimedFrame(std::int64_t position, FrameRate from, FrameRate to,
                           PlaybackSpeed speed, FrameRounding rounding);

} // 命名空间 sceneforge::media
