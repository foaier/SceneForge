#pragma once
#include "sequencesyncgroup.h"
#include <cstdint>

namespace sceneforge::project {
// 中间时间差可超过作品的 24 小时范围；最终放入位置仍由序列校验限制。
struct SequenceSyncDelta {
    std::int64_t numerator = 0, denominator = 1;
    bool operator==(const SequenceSyncDelta&) const = default;
};
SequenceSyncDelta sequenceSyncDelta(SequenceSyncPoint before, SequenceSyncPoint after);
SequenceSyncDelta subtractSequenceSyncDeltas(SequenceSyncDelta a, SequenceSyncDelta b);
std::int64_t sequenceSyncUnits(SequenceSyncDelta value, std::int64_t numerator, std::int64_t denominator);
media::FrameBoundary sequenceSyncBoundary(std::int64_t units, std::int64_t unitsPerSecond);
media::FrameBoundary sequenceSyncSourceTime(std::int64_t sourceIn, std::int64_t sourceRate, std::int64_t offsetSamples);
}
