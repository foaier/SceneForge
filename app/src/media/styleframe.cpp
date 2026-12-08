#include "styleframe.h"
#include <QColorSpace>
#include <QStringList>
#include <algorithm>
#include <array>
#include <cmath>

namespace sceneforge::media {
bool styleDisplayFrame(const QImage& input, const StyleSettings& s, QImage* output, QString* error,
    const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64
        || input.width() > 8192 || input.height() > 8192 || qint64(input.width()) * input.height() > 16LL * 1024 * 1024
        || (input.colorSpace().isValid() && input.colorSpace() != QColorSpace(QColorSpace::SRgb))
        || !QStringList{"monochrome", "sepia", "posterize"}.contains(s.mode)
        || !std::isfinite(s.levels) || s.levels < 2 || s.levels > 32 || !std::isfinite(s.strength) || s.strength < 0 || s.strength > 1)
        return fail(QStringLiteral("风格处理需要有效的 16 位 sRGB 画面、模式、色阶和强度。"));
    if (stopped()) return fail(QStringLiteral("画面风格处理已取消。"));
    if (s.strength == 0) { *output = input; return true; }
    auto result = input.copy(); if (result.isNull()) return fail(QStringLiteral("无法分配风格结果。"));
    const double levels = std::round(s.levels) - 1;
    for (int y = 0; y < result.height(); ++y) {
        if (stopped()) return fail(QStringLiteral("画面风格处理已取消。"));
        auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const auto p = row[x]; if (!p.alpha()) continue;
            const std::array<double, 3> original{p.red() / 65535., p.green() / 65535., p.blue() / 65535.}; auto styled = original;
            if (s.mode == "monochrome") styled.fill(.2126 * original[0] + .7152 * original[1] + .0722 * original[2]);
            else if (s.mode == "sepia") {
                styled = {.393 * original[0] + .769 * original[1] + .189 * original[2],
                    .349 * original[0] + .686 * original[1] + .168 * original[2],
                    .272 * original[0] + .534 * original[1] + .131 * original[2]};
            } else for (auto& v : styled) v = std::round(v * levels) / levels;
            std::array<quint16, 3> out{};
            for (size_t c = 0; c < 3; ++c) out[c] = quint16(std::lround(std::lerp(original[c], std::clamp(styled[c], 0., 1.), s.strength) * 65535));
            row[x] = QRgba64::fromRgba64(out[0], out[1], out[2], p.alpha());
        }
    }
    if (stopped()) return fail(QStringLiteral("画面风格处理已取消。"));
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
