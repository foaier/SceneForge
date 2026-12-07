#include "frametime.h"

#include <numeric>
#include <stdexcept>

namespace sceneforge::media {
namespace {
void validateSampleRate(int rate)
{
    if (rate < 8000 || rate > 192000)
        throw std::invalid_argument("sample rate outside 8–192 kHz");
}
}

FrameTime::FrameTime(FrameRate rate) : m_rate(rate)
{
    if (rate.numerator <= 0 || rate.denominator <= 0)
        throw std::invalid_argument("frame rate must be positive");
    const int divisor = std::gcd(rate.numerator, rate.denominator);
    m_rate.numerator /= divisor;
    m_rate.denominator /= divisor;
    if (m_rate.denominator > 1001 || m_rate.numerator < m_rate.denominator
        || m_rate.numerator > m_rate.denominator * 240)
        throw std::invalid_argument("frame rate outside supported rational range");
}

std::int64_t FrameTime::maximumFrame() const noexcept
{
    return 86400LL * m_rate.numerator / m_rate.denominator;
}

std::int64_t FrameTime::sampleAt(std::int64_t frame, int sampleRate) const
{
    validateSampleRate(sampleRate);
    if (frame < 0 || frame > maximumFrame())
        throw std::out_of_range("frame outside 24-hour sequence");
    // 正边界四舍五入、半采样向上；时长取两个边界之差，避免逐帧取整累计漂移。
    // 已限制帧率、采样率及 24 小时区间，乘积在 int64 范围内。
    return (frame * m_rate.denominator * sampleRate + m_rate.numerator / 2) / m_rate.numerator;
}

std::int64_t FrameTime::frameAtSample(std::int64_t sample, int sampleRate) const
{
    if (sample < 0 || sample >= sampleAt(maximumFrame(), sampleRate))
        throw std::out_of_range("sample outside sequence frame intervals");
    std::int64_t begin = 0, end = maximumFrame();
    while (begin + 1 < end) {
        const auto middle = begin + (end - begin) / 2;
        if (sampleAt(middle, sampleRate) <= sample) begin = middle;
        else end = middle;
    }
    return begin;
}

std::int64_t FrameTime::resampledLength(std::int64_t sourceSamples, int sourceRate, int targetRate)
{
    validateSampleRate(sourceRate);
    validateSampleRate(targetRate);
    if (sourceSamples < 0 || sourceSamples > 86400LL * sourceRate)
        throw std::out_of_range("source samples outside 24-hour range");
    // 与实际 PcmResampler 一致：覆盖最后一个源采样所需的输出帧数向上取整。
    return (sourceSamples * targetRate + sourceRate - 1) / sourceRate;
}

} // 命名空间 sceneforge::media
