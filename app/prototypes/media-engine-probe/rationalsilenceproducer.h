#pragma once
#include "framesampleclock.h"
#include "probechecks.h"
#include <atomic>

namespace sceneforge::probe {

struct RationalSilenceSource {
    explicit RationalSilenceSource(const FrameSampleClock &time) : clock(time) {}
    FrameSampleClock clock;
    std::atomic_bool failed = false;
};

// 每个绝对序列帧都有明确长度的静音，避免全空音轨回退到引擎浮点采样计算。
std::unique_ptr<Mlt::Producer> rationalSilenceProducer(Mlt::Profile &profile,
                                                     const std::shared_ptr<RationalSilenceSource> &source);

} // 命名空间 sceneforge::probe
