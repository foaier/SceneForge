#include "sharpenframe.h"
#include <algorithm>
#include <array>
#include <cmath>

namespace sceneforge::media {
bool sharpenDisplayFrame(const QImage& input, const SharpenSettings& s, QImage* output, QString* error,
    const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    const auto unit = [](double v) { return std::isfinite(v) && v >= 0 && v <= 1; };
    if (!output || !std::isfinite(s.amount) || s.amount < 0 || s.amount > 4 || !unit(s.threshold) || !unit(s.strength))
        return fail(QStringLiteral("锐化强度或细节阈值无效。"));
    QImage blurred;
    if (!blurDisplayFrame(input, {s.sigma, s.amount == 0 || s.strength == 0 ? 0. : 1.}, &blurred, error, cancelled)) return false;
    if (s.sigma == 0 || s.amount == 0 || s.strength == 0) { *output = input; return true; }
    auto result = input.copy(); if (result.isNull()) return fail(QStringLiteral("无法分配锐化结果。"));
    for (int y = 0; y < input.height(); ++y) {
        if (stopped()) return fail(QStringLiteral("画面锐化已取消。"));
        auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y)); const auto* soft = reinterpret_cast<const QRgba64*>(blurred.constScanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const auto p = row[x]; if (!p.alpha()) continue;
            const std::array<quint16, 3> original{p.red(), p.green(), p.blue()}, low{soft[x].red(), soft[x].green(), soft[x].blue()};
            std::array<double, 3> detail{}; double maximum = 0;
            for (size_t c = 0; c < 3; ++c) { detail[c] = (int(original[c]) - int(low[c])) / 65535.; maximum = std::max(maximum, std::abs(detail[c])); }
            if (maximum <= s.threshold) continue;
            std::array<quint16, 3> out{};
            for (size_t c = 0; c < 3; ++c) out[c] = quint16(std::lround(std::clamp(original[c] / 65535. + detail[c] * s.amount * s.strength, 0., 1.) * 65535));
            row[x] = QRgba64::fromRgba64(out[0], out[1], out[2], p.alpha());
        }
    }
    if (stopped()) return fail(QStringLiteral("画面锐化已取消。"));
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
