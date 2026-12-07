#pragma once

#include <cstdint>

namespace sceneforge::probe {

// 独立于候选媒体引擎的正向时间基准；范围为 1–240 fps、8–192 kHz、最多 24 小时。
class FrameSampleClock {
public:
    FrameSampleClock(int numerator, int denominator, int sampleRate);
    std::int64_t sampleBoundary(std::int64_t videoFrame) const;
    std::int64_t frameContainingSample(std::int64_t sample) const;
    std::int64_t maximumFrame() const noexcept;

private:
    int numerator_;
    int denominator_;
    int sampleRate_;
};

void checkRationalClock();

} // 命名空间 sceneforge::probe
