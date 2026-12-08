#include "frameboundary.h"
#include <numeric>
#include <stdexcept>

namespace sceneforge::media {
namespace {
constexpr std::int64_t maximumDenominator = 1000000000000LL;
FrameBoundary normalized(std::int64_t numerator, std::int64_t denominator)
{
    const auto divisor = std::gcd(numerator, denominator);
    FrameBoundary result{numerator / divisor, denominator / divisor};
    if (!validFrameBoundary(result)) throw std::out_of_range("exact frame boundary outside supported range");
    return result;
}
}
bool validFrameBoundary(FrameBoundary v) noexcept
{
    return v.denominator >= 1 && v.denominator <= maximumDenominator
        && v.numerator >= -86400LL * v.denominator && v.numerator <= 86400LL * v.denominator
        && std::gcd(v.numerator, v.denominator) == 1;
}
FrameBoundary frameBoundary(std::int64_t frame, FrameRate rate)
{
    const FrameTime clock(rate); rate = clock.rate();
    if (frame < -clock.maximumFrame() || frame > clock.maximumFrame())
        throw std::out_of_range("frame boundary outside 24 hours");
    return normalized(frame * rate.denominator, rate.numerator);
}
FrameBoundary shiftFrameBoundary(FrameBoundary value, std::int64_t frames, FrameRate rate)
{
    if (!validFrameBoundary(value)) throw std::invalid_argument("invalid exact frame boundary");
    const auto delta = frameBoundary(frames, rate);
    const auto common = std::gcd(value.denominator, delta.denominator);
    const auto multiplier = delta.denominator / common;
    if (value.denominator > maximumDenominator / multiplier)
        throw std::out_of_range("exact frame boundary precision exceeded");
    // 公分母 <= 1e12，两项绝对值各 <= 86400 秒，求和不会溢出 int64_t。
    return normalized(value.numerator * multiplier + delta.numerator * (value.denominator / common),
                      value.denominator * multiplier);
}
std::int64_t frameAtBoundary(FrameBoundary value, FrameRate rate)
{
    if (!validFrameBoundary(value)) throw std::invalid_argument("invalid exact frame boundary");
    rate = FrameTime(rate).rate();
    // 先分离整秒，避免将完整时间分子乘帧率造成溢出；余数积最大约 2.4e17。
    auto seconds = value.numerator / value.denominator;
    auto fraction = value.numerator % value.denominator;
    if (fraction < 0) { --seconds; fraction += value.denominator; }
    const auto whole = seconds * rate.numerator;
    auto frames = whole / rate.denominator;
    auto remainder = whole % rate.denominator;
    if (remainder < 0) { --frames; remainder += rate.denominator; }
    const auto denominator = value.denominator * rate.denominator;
    const auto numerator = remainder * value.denominator + fraction * rate.numerator;
    return frames + (numerator + denominator / 2) / denominator;
}
FrameBoundary subtractFrameBoundaries(FrameBoundary value, FrameBoundary origin)
{
    if (!validFrameBoundary(value) || !validFrameBoundary(origin)) throw std::invalid_argument("invalid exact time subtraction");
    const auto common = std::gcd(value.denominator, origin.denominator);
    const auto multiplier = origin.denominator / common;
    if (value.denominator > maximumDenominator / multiplier) throw std::out_of_range("exact time precision exceeded");
    return normalized(value.numerator * multiplier - origin.numerator * (value.denominator / common),
        value.denominator * multiplier);
}
} // 命名空间 sceneforge::media
