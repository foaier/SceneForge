#include "framesampleclock.h"

#include <numeric>
#include <stdexcept>

namespace sceneforge::probe {

FrameSampleClock::FrameSampleClock(int numerator, int denominator, int sampleRate)
    : numerator_(numerator), denominator_(denominator), sampleRate_(sampleRate)
{
    if (numerator <= 0 || denominator <= 0)
        throw std::invalid_argument("frame rate must be positive");
    const int factor = std::gcd(numerator_, denominator_);
    numerator_ /= factor;
    denominator_ /= factor;
    if (denominator_ > 1001 || numerator_ < denominator_ || numerator_ > denominator_ * 240
        || sampleRate_ < 8000 || sampleRate_ > 192000)
        throw std::invalid_argument("frame/sample rate outside the prototype range");
}

std::int64_t FrameSampleClock::maximumFrame() const noexcept
{
    return 86400LL * numerator_ / denominator_;
}

std::int64_t FrameSampleClock::sampleBoundary(std::int64_t videoFrame) const
{
    if (videoFrame < 0 || videoFrame > maximumFrame())
        throw std::out_of_range("video frame outside the 24-hour prototype range");
    // 构造及帧范围约束保证乘积不超过 4e15；正向边界四舍五入到最近的采样帧。
    // 片段长度必须取两个边界的差，不能逐帧把同一小数长度分别取整再累计。
    return (videoFrame * denominator_ * sampleRate_ + numerator_ / 2) / numerator_;
}

std::int64_t FrameSampleClock::frameContainingSample(std::int64_t sample) const
{
    if (sample < 0 || sample >= sampleBoundary(maximumFrame()))
        throw std::out_of_range("sample outside the 24-hour prototype range");
    // 反查同一组取整边界，避免把已舍入的设备采样重新按浮点 fps 换算。
    std::int64_t first = 0;
    std::int64_t end = maximumFrame();
    while (first + 1 < end) {
        const auto middle = first + (end - first) / 2;
        if (sampleBoundary(middle) <= sample) first = middle;
        else end = middle;
    }
    return first;
}

} // 命名空间 sceneforge::probe
