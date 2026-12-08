#include "retimedframe.h"

#include <numeric>
#include <stdexcept>

namespace sceneforge::media {

bool validPlaybackSpeed(PlaybackSpeed speed) noexcept
{
    return speed.numerator >= 1 && speed.numerator <= 1000
        && speed.denominator >= 1 && speed.denominator <= 1000
        && speed.numerator <= 16 * speed.denominator && speed.denominator <= 16 * speed.numerator
        && std::gcd(speed.numerator, speed.denominator) == 1;
}

std::int64_t mapRetimedFrame(std::int64_t position, FrameRate from, FrameRate to,
                           PlaybackSpeed speed, FrameRounding rounding)
{
    const FrameTime input(from), output(to);
    if (!validPlaybackSpeed(speed) || position < -2 * input.maximumFrame() || position > 2 * input.maximumFrame())
        throw std::out_of_range("retimed frame position or speed outside supported range");
    from = input.rate(); to = output.rate();
    const bool negative = position < 0;
    const auto magnitude = negative ? -position : position;
    // 不把整个分子再乘倍速：先按最终分母分离整数与余数。
    // 原分子 < 1e16、余数乘倍速分子 < 2.5e14，全部计算可用标准 int64_t。
    const auto numerator = magnitude * from.denominator * to.numerator;
    const auto denominator = std::int64_t(from.numerator) * to.denominator * speed.denominator;
    const auto fraction = (numerator % denominator) * speed.numerator;
    const auto whole = numerator / denominator * speed.numerator + fraction / denominator;
    const auto remainder = fraction % denominator;
    switch (rounding) {
    case FrameRounding::Down: return negative ? -whole - (remainder != 0) : whole;
    case FrameRounding::Up: return negative ? -whole : whole + (remainder != 0);
    // 恰好半帧始终向正方向取整，与普通位置换算一致。
    case FrameRounding::Nearest:
        return negative ? -whole - (remainder > denominator / 2)
                        : whole + (remainder >= (denominator + 1) / 2);
    }
    throw std::invalid_argument("unknown retimed frame rounding rule");
}

} // 命名空间 sceneforge::media
