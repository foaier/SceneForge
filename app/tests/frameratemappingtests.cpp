#include "../src/media/frameratemapping.h"

#include <array>
#include <cstddef>
#include <functional>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool condition, const char* message,
             std::source_location where = std::source_location::current())
{
    if (!condition) throw std::runtime_error(std::to_string(where.line()) + ": " + message);
}
void rejects(const std::function<void()>& action)
{
    bool rejected = false;
    try { action(); } catch (const std::exception&) { rejected = true; }
    require(rejected, "invalid mapping accepted");
}
void knownBoundaries()
{
    require(mapFramePosition(25, {25, 1}, {30, 1}, FrameRounding::Nearest) == 30, "one second moved");
    require(mapFramePosition(1, {2, 1}, {1, 1}, FrameRounding::Nearest) == 1, "half-frame rule changed");
    require(mapFramePosition(1001, {30000, 1001}, {24, 1}, FrameRounding::Down) == 801, "fractional source mapping wrong");
    require(mapFramePosition(24000, {24000, 1001}, {30000, 1001}, FrameRounding::Nearest) == 30000,
        "fractional rates drifted");
    require(mapFramePosition(86400, {1, 1}, {240, 1}, FrameRounding::Up) == 20736000, "24-hour mapping wrong");
    require(mapFramePosition(86400, {1, 1}, {30000, 1001}, FrameRounding::Up) == 2589411,
        "final partial frame was silently discarded");
    // 24 fps 素材以 30 fps 正常速度播放：首秒确实有六个重复帧，源帧不越界。
    std::array<int, 24> samples{};
    for (int frame = 0; frame < 30; ++frame) {
        const auto source = mapFramePosition(frame, {30, 1}, {24, 1}, FrameRounding::Down);
        require(source >= 0 && source < 24, "source sampling escaped clip");
        ++samples[static_cast<std::size_t>(source)];
    }
    int repeated = 0;
    for (const auto count : samples) { require(count == 1 || count == 2, "source frame missing"); repeated += count - 1; }
    require(repeated == 6, "incorrect repeated frame cadence");
}
void orderingAndErrorBounds()
{
    const std::array rates{FrameRate{1, 1}, FrameRate{24, 1}, FrameRate{25, 1}, FrameRate{30, 1},
        FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}, FrameRate{240240, 1001}};
    for (const auto from : rates) for (const auto to : rates) {
        std::int64_t previous = -1;
        const auto maximum = FrameTime(from).maximumFrame();
        // 用交叉相乘检查真实时间在相邻目标帧之间，独立验证取整误差和单调性。
        for (std::int64_t frame = 0; frame <= maximum; frame += 997) {
            const auto down = mapFramePosition(frame, from, to, FrameRounding::Down);
            const auto nearest = mapFramePosition(frame, from, to, FrameRounding::Nearest);
            const auto up = mapFramePosition(frame, from, to, FrameRounding::Up);
            const auto scaledTime = frame * from.denominator * to.numerator;
            const auto unit = std::int64_t(from.numerator) * to.denominator;
            require(down * unit <= scaledTime && (down + 1) * unit > scaledTime, "floor time bound wrong");
            require(up * unit >= scaledTime && (up - 1) * unit < scaledTime, "ceil time bound wrong");
            const auto error = nearest * unit - scaledTime;
            require(error * 2 <= unit && error * 2 > -unit, "nearest error exceeds half-frame");
            require(nearest >= previous && nearest >= down && nearest <= up, "mapping reversed time");
            previous = nearest;
        }
    }
    rejects([] { mapFramePosition(-1, {25, 1}, {30, 1}, FrameRounding::Nearest); });
    rejects([] { mapFramePosition(std::numeric_limits<std::int64_t>::max(), {25, 1}, {30, 1}, FrameRounding::Nearest); });
    rejects([] { mapFramePosition(0, {0, 1}, {30, 1}, FrameRounding::Nearest); });
    rejects([] { mapFramePosition(0, {25, 1}, {241, 1}, FrameRounding::Nearest); });
    rejects([] { mapFramePosition(0, {25, 1}, {30, 1}, static_cast<FrameRounding>(99)); });
}
}
int main()
{
    try { knownBoundaries(); orderingAndErrorBounds(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    std::cout << "PASS rational frame mapping, cadence, 24-hour bounds and invalid input\n";
    return 0;
}
