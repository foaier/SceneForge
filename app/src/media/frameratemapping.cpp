#include "frameratemapping.h"

#include <stdexcept>

namespace sceneforge::media {

std::int64_t mapFramePosition(std::int64_t frame, FrameRate from, FrameRate to,
                             FrameRounding rounding)
{
    const FrameTime input(from), output(to);
    if (frame < 0 || frame > input.maximumFrame())
        throw std::out_of_range("frame mapping outside 24-hour source range");
    from = input.rate();
    to = output.rate();
    // FrameTime 限定分母 <= 1001、帧率 <= 240。约分后的最大乘积小于 5e15，
    // 可用标准 int64_t 精确计算，避免经浮点秒往返造成边界漂移。
    const auto numerator = frame * from.denominator * to.numerator;
    const auto denominator = std::int64_t(from.numerator) * to.denominator;
    switch (rounding) {
    case FrameRounding::Down: return numerator / denominator;
    case FrameRounding::Nearest: return (numerator + denominator / 2) / denominator;
    case FrameRounding::Up: return (numerator + denominator - 1) / denominator;
    }
    throw std::invalid_argument("unknown frame rounding rule");
}

} // 命名空间 sceneforge::media
