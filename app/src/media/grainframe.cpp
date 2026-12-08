#include "grainframe.h"
#include <QColorSpace>
#include <algorithm>
#include <array>
#include <cmath>

namespace sceneforge::media {
namespace {
std::uint64_t mix(std::uint64_t value)
{
    value = (value ^ (value >> 30)) * UINT64_C(0xbf58476d1ce4e5b9);
    value = (value ^ (value >> 27)) * UINT64_C(0x94d049bb133111eb);
    return value ^ (value >> 31);
}
double noise(const GrainSettings& s, int x, int y, int channel)
{
    const auto value = mix(s.seed ^ mix(std::uint64_t(s.frame) + UINT64_C(0x9e3779b97f4a7c15))
        ^ mix(std::uint64_t(x) + UINT64_C(0xd1b54a32d192ed03))
        ^ mix(std::uint64_t(y) + UINT64_C(0x94d049bb133111eb)) ^ mix(std::uint64_t(channel) + 1));
    return double(value >> 11) / 9007199254740992. * 2 - 1;
}
}
bool grainDisplayFrame(const QImage& input, const GrainSettings& s, QImage* output, QString* error,
    const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64
        || input.width() > 8192 || input.height() > 8192 || qint64(input.width()) * input.height() > 16LL * 1024 * 1024
        || (input.colorSpace().isValid() && input.colorSpace() != QColorSpace(QColorSpace::SRgb))
        || !std::isfinite(s.amount) || s.amount < 0 || s.amount > .5 || !std::isfinite(s.size) || s.size < 1 || s.size > 128
        || !std::isfinite(s.strength) || s.strength < 0 || s.strength > 1 || s.frame < 0 || s.frame > 86400LL * 240)
        return fail(QStringLiteral("颗粒需要有效的 16 位 sRGB 画面、尺寸、强度和原素材帧。"));
    if (stopped()) return fail(QStringLiteral("画面颗粒处理已取消。"));
    if (s.amount == 0 || s.strength == 0) { *output = input; return true; }
    auto result = input.copy(); if (result.isNull()) return fail(QStringLiteral("无法分配颗粒结果。"));
    for (int y = 0; y < result.height(); ++y) {
        if (stopped()) return fail(QStringLiteral("画面颗粒处理已取消。"));
        auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const auto p = row[x]; if (!p.alpha()) continue;
            const double gx = x / s.size, gy = y / s.size; const int ix = int(std::floor(gx)), iy = int(std::floor(gy));
            const std::array<quint16, 3> original{p.red(), p.green(), p.blue()}; std::array<quint16, 3> out{};
            for (size_t c = 0; c < 3; ++c) {
                const int channel = s.colored ? int(c) : 0;
                const double n = std::lerp(std::lerp(noise(s, ix, iy, channel), noise(s, ix + 1, iy, channel), gx - ix),
                    std::lerp(noise(s, ix, iy + 1, channel), noise(s, ix + 1, iy + 1, channel), gx - ix), gy - iy);
                out[c] = quint16(std::lround(std::clamp(original[c] / 65535. + n * s.amount * s.strength, 0., 1.) * 65535));
            }
            row[x] = QRgba64::fromRgba64(out[0], out[1], out[2], p.alpha());
        }
    }
    if (stopped()) return fail(QStringLiteral("画面颗粒处理已取消。"));
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
