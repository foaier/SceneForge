#pragma once

#include <cstdint>

namespace sceneforge::media {

struct FrameRate {
    int numerator = 25;
    int denominator = 1;
    bool operator==(const FrameRate&) const = default;
};

// 视频帧及声音采样共享精确边界；不经浮点秒或整数毫秒往返。
class FrameTime final {
public:
    explicit FrameTime(FrameRate rate);
    FrameRate rate() const noexcept { return m_rate; }
    std::int64_t maximumFrame() const noexcept;
    std::int64_t sampleAt(std::int64_t frame, int sampleRate) const;
    std::int64_t frameAtSample(std::int64_t sample, int sampleRate) const;
    static std::int64_t resampledLength(std::int64_t sourceSamples, int sourceRate, int targetRate);
private:
    FrameRate m_rate;
};

} // 命名空间 sceneforge::media
