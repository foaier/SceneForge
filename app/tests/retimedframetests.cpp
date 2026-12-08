#include "../src/media/retimedframe.h"
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
template<class Action> void rejected(Action action)
{
    bool failed = false;
    try { action(); } catch (const std::exception&) { failed = true; }
    require(failed, "invalid retiming input accepted");
}
void exactExamples()
{
    // 3/2 倍速先乘再取整：第 1 帧来自原第 1 帧，第 2 帧来自原第 3 帧。
    const std::array<std::int64_t, 8> forward{0, 1, 3, 4, 6, 7, 9, 10};
    for (std::size_t i = 0; i < forward.size(); ++i)
        require(mapRetimedFrame(std::int64_t(i), {25, 1}, {25, 1}, {3, 2}, FrameRounding::Down) == forward[i], "fractional speed cadence wrong");
    require(mapRetimedFrame(1, {50, 1}, {25, 1}, {3, 2}, FrameRounding::Down) == 0
        && mapRetimedFrame(2, {50, 1}, {25, 1}, {3, 2}, FrameRounding::Down) == 1, "rate and speed rounded separately");
    for (std::int64_t i = -100; i <= 100; ++i) {
        require(mapRetimedFrame(i, {25, 1}, {25, 1}, {1, 2}, FrameRounding::Down) == std::int64_t(std::floor(i / 2.0)), "negative floor wrong");
        require(mapRetimedFrame(i, {25, 1}, {25, 1}, {1, 2}, FrameRounding::Up) == std::int64_t(std::ceil(i / 2.0)), "negative ceiling wrong");
        require(mapRetimedFrame(i, {25, 1}, {25, 1}, {1, 2}, FrameRounding::Nearest) == std::int64_t(std::floor(i / 2.0 + .5)), "signed half rounding wrong");
    }
}
void rateAndSpeedMatrix()
{
    const std::array<FrameRate, 6> rates{{{24000, 1001}, {30000, 1001}, {60000, 1001}, {25, 1}, {1, 1}, {240, 1}}};
    const std::array<PlaybackSpeed, 7> speeds{{{1, 16}, {2, 3}, {1, 1}, {3, 2}, {16, 1}, {999, 1000}, {1000, 999}}};
    for (const auto from : rates) for (const auto to : rates) for (const auto speed : speeds) {
        // 小区间以完整整数乘积作独立参考，核对混合帧率、正负相位和各舍入方向。
        for (std::int64_t frame = -401; frame <= 401; ++frame) {
            const auto n = frame * from.denominator * to.numerator * speed.numerator;
            const auto d = std::int64_t(from.numerator) * to.denominator * speed.denominator;
            const auto floor = n / d - (n < 0 && n % d != 0);
            const auto remainder = n - floor * d;
            require(mapRetimedFrame(frame, from, to, speed, FrameRounding::Down) == floor
                && mapRetimedFrame(frame, from, to, speed, FrameRounding::Up) == floor + (remainder != 0)
                && mapRetimedFrame(frame, from, to, speed, FrameRounding::Nearest) == floor + (2 * remainder >= d), "independent rate/speed matrix mismatch");
        }
    }
}
void limits()
{
    // 接近最大有理帧率和最大倍速分子；直接连乘会溢出，整秒结果可独立精确求得。
    const FrameRate rate{240239, 1001};
    const auto frames = 172000LL * 240239 / 1001;
    for (const auto speed : {PlaybackSpeed{1000, 63}, PlaybackSpeed{63, 1000}}) {
        const auto n = frames * speed.numerator, d = std::int64_t(speed.denominator);
        require(mapRetimedFrame(frames, rate, rate, speed, FrameRounding::Down) == n / d
            && mapRetimedFrame(-frames, rate, rate, speed, FrameRounding::Down) == -n / d - (n % d != 0), "large same-rate position overflowed");
    }
    for (const auto speed : {PlaybackSpeed{0, 1}, {1, 0}, {2, 2}, {17, 1}, {1, 17}, {1001, 1000}, {-1, 1}}) {
        require(!validPlaybackSpeed(speed), "invalid speed valid");
        rejected([&] { mapRetimedFrame(0, {25, 1}, {25, 1}, speed, FrameRounding::Down); });
    }
    rejected([] { mapRetimedFrame(std::numeric_limits<std::int64_t>::min(), {25, 1}, {25, 1}, {}, FrameRounding::Down); });
    rejected([] { mapRetimedFrame(4320001, {25, 1}, {25, 1}, {}, FrameRounding::Down); });
    rejected([] { mapRetimedFrame(0, {0, 1}, {25, 1}, {}, FrameRounding::Down); });
    rejected([] { mapRetimedFrame(0, {25, 1}, {25, 1}, {}, static_cast<FrameRounding>(99)); });
}
}
int main()
{
    try {
        exactExamples(); rateAndSpeedMatrix(); limits();
        std::cout << "PASS exact speed/rate cadence, signed rounding, independent matrix, 48-hour limits and rejection\n";
        return 0;
    } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
