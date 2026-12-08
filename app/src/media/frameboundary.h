#pragma once
#include "frameratemapping.h"
#include <cstdint>

namespace sceneforge::media {
// 约分后的精确秒数；分母上限保证所有受支持帧率的映射可用标准 64 位整数完成。
// 允许不足半帧的负锚点，最终是否落在序列范围由调用方按目标帧率检查。
struct FrameBoundary {
    std::int64_t numerator = 0, denominator = 1;
    bool operator==(const FrameBoundary&) const = default;
};
bool validFrameBoundary(FrameBoundary value) noexcept;
FrameBoundary frameBoundary(std::int64_t frame, FrameRate rate);
FrameBoundary shiftFrameBoundary(FrameBoundary value, std::int64_t frames, FrameRate rate);
FrameBoundary subtractFrameBoundaries(FrameBoundary value, FrameBoundary origin);
std::int64_t frameAtBoundary(FrameBoundary value, FrameRate rate);
} // 命名空间 sceneforge::media
