#include "sequencesynctime.h"
#include <numeric>
#include <stdexcept>

namespace sceneforge::project {
namespace {
constexpr std::int64_t maximumDenominator = 1000000000000LL;
constexpr std::int64_t maximumSeconds = 8 * 86400LL;
bool valid(SequenceSyncDelta v)
{
    return v.denominator >= 1 && v.denominator <= maximumDenominator
        && v.numerator >= -maximumSeconds * v.denominator && v.numerator <= maximumSeconds * v.denominator
        && std::gcd(v.numerator, v.denominator) == 1;
}
SequenceSyncDelta normal(std::int64_t numerator, std::int64_t denominator)
{
    if (denominator <= 0) throw std::invalid_argument("同步时间单位无效。");
    const auto divisor = std::gcd(numerator, denominator);
    SequenceSyncDelta result{numerator / divisor, denominator / divisor};
    if (!valid(result)) throw std::out_of_range("同步时间差或精度超出支持范围。");
    return result;
}
SequenceSyncDelta value(media::FrameBoundary boundary)
{
    if (!media::validFrameBoundary(boundary)) throw std::invalid_argument("同步基准时间损坏。");
    return {boundary.numerator, boundary.denominator};
}
media::FrameBoundary boundary(SequenceSyncDelta v)
{
    media::FrameBoundary result{v.numerator, v.denominator};
    if (!media::validFrameBoundary(result)) throw std::out_of_range("同步基准超过作品时间范围。");
    return result;
}
}
SequenceSyncDelta subtractSequenceSyncDeltas(SequenceSyncDelta a, SequenceSyncDelta b)
{
    if (!valid(a) || !valid(b)) throw std::invalid_argument("同步时间差无效。");
    const auto common = std::gcd(a.denominator, b.denominator), multiplier = b.denominator / common;
    if (a.denominator > maximumDenominator / multiplier) throw std::out_of_range("同步时间精度超出支持范围。");
    // 含负取样起点的两次相对变化可超过四天；公分母限制保证求差仍不溢出 int64_t。
    return normal(a.numerator * multiplier - b.numerator * (a.denominator / common), a.denominator * multiplier);
}
SequenceSyncDelta sequenceSyncDelta(SequenceSyncPoint before, SequenceSyncPoint after)
{
    const auto initial = subtractSequenceSyncDeltas(value(before.timeline), value(before.source));
    const auto current = subtractSequenceSyncDeltas(value(after.timeline), value(after.source));
    return subtractSequenceSyncDeltas(current, initial);
}
std::int64_t sequenceSyncUnits(SequenceSyncDelta v, std::int64_t numerator, std::int64_t denominator)
{
    if (!valid(v) || numerator < 1 || numerator > 240240 || denominator < 1 || denominator > 1001)
        throw std::invalid_argument("同步位置的换算单位无效。");
    // 先拆整秒，防止大时间分子乘采样率溢出；恰好半单位向正方向取整。
    auto seconds = v.numerator / v.denominator, fraction = v.numerator % v.denominator;
    if (fraction < 0) { --seconds; fraction += v.denominator; }
    const auto whole = seconds * numerator;
    auto units = whole / denominator, remainder = whole % denominator;
    if (remainder < 0) { --units; remainder += denominator; }
    const auto divisor = v.denominator * denominator;
    return units + (remainder * v.denominator + fraction * numerator + divisor / 2) / divisor;
}
media::FrameBoundary sequenceSyncBoundary(std::int64_t units, std::int64_t unitsPerSecond)
{
    if (unitsPerSecond < 1 || unitsPerSecond > 192000 || units < -86400LL * unitsPerSecond || units > 86400LL * unitsPerSecond)
        throw std::out_of_range("同步位置超过 24 小时范围。");
    return boundary(normal(units, unitsPerSecond));
}
media::FrameBoundary sequenceSyncSourceTime(std::int64_t sourceIn, std::int64_t sourceRate, std::int64_t offsetSamples)
{
    const auto source = value(sequenceSyncBoundary(sourceIn, sourceRate));
    auto offset = value(sequenceSyncBoundary(offsetSamples, 48000)); offset.numerator = -offset.numerator;
    return boundary(subtractSequenceSyncDeltas(source, offset));
}
}
