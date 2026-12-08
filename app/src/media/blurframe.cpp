#include "blurframe.h"
#include <QColorSpace>
#include <algorithm>
#include <array>
#include <cmath>
#include <new>
#include <vector>

namespace sceneforge::media {
namespace {
using Pixel = std::array<float, 4>;
bool pass(const std::vector<Pixel>& input, std::vector<Pixel>* output, int width, int height,
    int radius, double fraction, bool horizontal, const std::atomic_bool* cancelled)
{
    const int lines = horizontal ? height : width, length = horizontal ? width : height;
    const auto at = [&](int line, int p) { return horizontal ? size_t(line) * width + p : size_t(p) * width + line; };
    for (int line = 0; line < lines; ++line) {
        if (cancelled && cancelled->load()) return false;
        std::array<double, 4> sum{}, wider{};
        for (int p = -radius; p <= radius; ++p)
            for (size_t c = 0; c < 4; ++c) sum[c] += input[at(line, std::clamp(p, 0, length - 1))][c];
        if (fraction > 0) for (size_t c = 0; c < 4; ++c)
            wider[c] = sum[c] + input[at(line, 0)][c] + input[at(line, std::min(radius + 1, length - 1))][c];
        for (int p = 0; p < length; ++p) {
            auto& target = (*output)[at(line, p)];
            for (size_t c = 0; c < 4; ++c) {
                target[c] = float(fraction == 0 ? sum[c] / (2 * radius + 1)
                    : std::lerp(sum[c] / (2 * radius + 1), wider[c] / (2 * radius + 3), fraction));
                sum[c] += double(input[at(line, std::min(p + radius + 1, length - 1))][c])
                    - input[at(line, std::max(p - radius, 0))][c];
                if (fraction > 0) wider[c] += double(input[at(line, std::min(p + radius + 2, length - 1))][c])
                    - input[at(line, std::max(p - radius - 1, 0))][c];
            }
        }
    }
    return true;
}
}
bool blurDisplayFrame(const QImage& input, const BlurSettings& s, QImage* output, QString* error,
    const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64
        || input.width() > 8192 || input.height() > 8192 || qint64(input.width()) * input.height() > 16LL * 1024 * 1024
        || (input.colorSpace().isValid() && input.colorSpace() != QColorSpace(QColorSpace::SRgb))
        || !std::isfinite(s.sigma) || s.sigma < 0 || s.sigma > 128
        || !std::isfinite(s.strength) || s.strength < 0 || s.strength > 1)
        return fail(QStringLiteral("模糊需要有效的 16 位 sRGB 画面、半径和强度。"));
    if (stopped()) return fail(QStringLiteral("画面模糊已取消。"));
    if (s.sigma == 0 || s.strength == 0) { *output = input; return true; }
    try {
        const size_t size = size_t(input.width()) * input.height();
        std::vector<Pixel> values(size), scratch(size);
        for (int y = 0; y < input.height(); ++y) {
            if (stopped()) return fail(QStringLiteral("画面模糊已取消。"));
            const auto* row = reinterpret_cast<const QRgba64*>(input.constScanLine(y));
            for (int x = 0; x < input.width(); ++x) {
                const auto p = row[x]; const float a = p.alpha() / 65535.f;
                values[size_t(y) * input.width() + x] = {p.red() / 65535.f * a, p.green() / 65535.f * a, p.blue() / 65535.f * a, a};
            }
        }
        // 三次盒式滤波匹配目标方差；在相邻半径间插值，避免动画跨整数半径时突然跳变。
        const int lower = int(std::floor((std::sqrt(4 * s.sigma * s.sigma + 1) - 1) / 2));
        const double widerPasses = std::clamp((s.sigma * s.sigma - lower * (lower + 1)) * 3 / (2. * (lower + 1)), 0., 3.);
        for (int step = 0; step < 3; ++step) {
            int radius = lower; double fraction = std::clamp(widerPasses - step, 0., 1.);
            if (fraction == 1) { ++radius; fraction = 0; }
            if (!radius && fraction == 0) continue;
            if (!pass(values, &scratch, input.width(), input.height(), radius, fraction, true, cancelled)
                || !pass(scratch, &values, input.width(), input.height(), radius, fraction, false, cancelled))
                return fail(QStringLiteral("画面模糊已取消。"));
        }
        auto result = input.copy(); if (result.isNull()) return fail(QStringLiteral("无法分配模糊结果。"));
        const double strength = s.strength;
        for (int y = 0; y < result.height(); ++y) {
            if (stopped()) return fail(QStringLiteral("画面模糊已取消。"));
            auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
            for (int x = 0; x < result.width(); ++x) {
                const auto p = row[x]; const auto& blurred = values[size_t(y) * result.width() + x];
                const double a = p.alpha() / 65535., outAlpha = std::clamp(std::lerp(a, double(blurred[3]), strength), 0., 1.);
                if (outAlpha <= 0) { row[x].setAlpha(0); continue; }
                const std::array<quint16, 3> codes{p.red(), p.green(), p.blue()}; std::array<quint16, 3> out{};
                for (size_t c = 0; c < 3; ++c) out[c] = quint16(std::lround(std::clamp(std::lerp(codes[c] / 65535. * a, double(blurred[c]), strength) / outAlpha, 0., 1.) * 65535));
                row[x] = QRgba64::fromRgba64(out[0], out[1], out[2], quint16(std::lround(outAlpha * 65535)));
            }
        }
        if (stopped()) return fail(QStringLiteral("画面模糊已取消。"));
        *output = std::move(result); return true;
    } catch (const std::bad_alloc&) { return fail(QStringLiteral("模糊工作区内存不足，原画面保持。")); }
}
} // 命名空间 sceneforge::media
