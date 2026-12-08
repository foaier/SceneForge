#include "displayscopes.h"
#include <QColorSpace>
#include <algorithm>
#include <new>

namespace sceneforge::media {
bool analyzeDisplayScopes(const QImage& input, int requestedColumns, DisplayScopes* output,
    QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64 || input.width() > 8192 || input.height() > 8192
        || std::uint64_t(input.width()) * std::uint64_t(input.height()) > 16ULL * 1024 * 1024
        || requestedColumns < 1 || requestedColumns > 512
        || (input.colorSpace().isValid() && input.colorSpace() != QColorSpace(QColorSpace::SRgb)))
        return fail(QStringLiteral("画面分析需要有效的 16 位 sRGB 显示帧及 1–512 列波形规格。"));
    if (stopped()) return fail(QStringLiteral("画面分析已取消。"));
    DisplayScopes result; result.columns = std::min(requestedColumns, input.width());
    try { result.waveform.resize(std::size_t(result.columns) * 256); }
    catch (const std::bad_alloc&) { return fail(QStringLiteral("无法分配波形分析工作区。")); }
    result.pixels = std::uint64_t(input.width()) * std::uint64_t(input.height());
    for (int y = 0; y < input.height(); ++y) {
        if (stopped()) return fail(QStringLiteral("画面分析已取消。"));
        const auto* row = reinterpret_cast<const QRgba64*>(input.constScanLine(y));
        for (int x = 0; x < input.width(); ++x) {
            const auto pixel = row[x];
            const auto overBlack = [&](quint16 v) { return (std::uint64_t(v) * pixel.alpha() + 32767) / 65535; };
            const std::array<std::uint64_t, 3> rgb{overBlack(pixel.red()), overBlack(pixel.green()), overBlack(pixel.blue())};
            const auto luma = (rgb[0] * 2126 + rgb[1] * 7152 + rgb[2] * 722 + 5000) / 10000;
            for (std::size_t c = 0; c < rgb.size(); ++c) ++result.histogram[c][rgb[c] >> 8];
            ++result.histogram[3][luma >> 8];
            const auto column = x * result.columns / input.width();
            ++result.waveform[std::size_t(column) * 256 + (luma >> 8)];
        }
    }
    if (stopped()) return fail(QStringLiteral("画面分析已取消。"));
    *output = std::move(result); return true;
}
}
