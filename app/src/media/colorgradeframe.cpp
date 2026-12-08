#include "colorgradeframe.h"
#include <QColorSpace>
#include <algorithm>
#include <cmath>
#include <cstddef>

namespace sceneforge::media {
namespace {
struct TransferTables {
    std::array<double, 65536> linear{};
    std::array<double, 65537> encoded{};
    TransferTables() {
        for (std::size_t i = 0; i < linear.size(); ++i) {
            const double v = double(i) / 65535;
            linear[i] = v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4);
        }
        for (std::size_t i = 0; i < encoded.size(); ++i) {
            const double v = double(i) / 65536;
            encoded[i] = v <= .0031308 ? v * 12.92 : 1.055 * std::pow(v, 1 / 2.4) - .055;
        }
    }
    double encode(double v) const {
        if (v <= 0) return 0;
        if (v >= 1) return 1;
        const double position = v * 65536; const auto first = std::size_t(position);
        return std::lerp(encoded[first], encoded[first + 1], position - double(first));
    }
};
double curve(double value, const std::array<double, 3>& points)
{
    const std::array<double, 5> nodes{0, points[0], points[1], points[2], 1};
    const double position = std::clamp(value, 0., 1.) * 4;
    const auto index = std::min(std::size_t(position), std::size_t(3));
    return std::lerp(nodes[index], nodes[index + 1], position - double(index));
}
}
bool validColorGradeSettings(const ColorGradeSettings& s)
{
    const auto in = [](double v, double first, double last) { return std::isfinite(v) && v >= first && v <= last; };
    return in(s.exposure, -8, 8) && in(s.temperature, -1, 1) && in(s.tint, -1, 1)
        && in(s.contrast, 0, 4) && in(s.saturation, 0, 3) && in(s.strength, 0, 1)
        && std::all_of(s.balance.cbegin(), s.balance.cend(), [&](double v) { return in(v, 0, 4); })
        && std::all_of(s.curve.cbegin(), s.curve.cend(), [&](double v) { return in(v, 0, 1); });
}
bool gradeDisplayFrame(const QImage& input, const ColorGradeSettings& s, QImage* output,
    QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto stopped = [&] { return cancelled && cancelled->load(); };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64 || !validColorGradeSettings(s)
        || input.width() > 8192 || input.height() > 8192 || qint64(input.width()) * input.height() > 16LL * 1024 * 1024
        || (input.colorSpace().isValid() && input.colorSpace() != QColorSpace(QColorSpace::SRgb)))
        return fail(QStringLiteral("调色需要已转换的 16 位 sRGB 显示画面及有效参数。"));
    if (stopped()) return fail(QStringLiteral("画面调色已取消。"));
    if (s == ColorGradeSettings{} || s.strength == 0) { *output = input; return true; }
    // 每个色彩传递表只初始化一次，避免逐像素重复计算幂函数；编码使用相邻表项插值。
    static const TransferTables transfer;
    auto result = input.copy();
    if (result.isNull()) return fail(QStringLiteral("无法分配调色工作画面。"));
    const double exposure = std::exp2(s.exposure);
    const std::array<double, 3> gains{
        exposure * std::exp2(s.temperature * .5 + s.tint * .25) * s.balance[0],
        exposure * std::exp2(-s.tint * .5) * s.balance[1],
        exposure * std::exp2(-s.temperature * .5 + s.tint * .25) * s.balance[2]};
    for (int y = 0; y < result.height(); ++y) {
        if (stopped()) return fail(QStringLiteral("画面调色已取消。"));
        auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            const auto source = row[x];
            if (!source.alpha()) continue;
            const std::array<quint16, 3> codes{source.red(), source.green(), source.blue()};
            std::array<double, 3> linear;
            for (std::size_t c = 0; c < linear.size(); ++c) linear[c] = .18 + (transfer.linear[codes[c]] * gains[c] - .18) * s.contrast;
            const double luminance = .2126 * linear[0] + .7152 * linear[1] + .0722 * linear[2];
            std::array<quint16, 3> values;
            for (std::size_t c = 0; c < values.size(); ++c) {
                const double adjusted = luminance + (linear[c] - luminance) * s.saturation;
                const auto graded = curve(transfer.encode(adjusted), s.curve);
                values[c] = quint16(std::lround(std::lerp(double(codes[c]) / 65535, graded, s.strength) * 65535));
            }
            row[x] = QRgba64::fromRgba64(values[0], values[1], values[2], source.alpha());
        }
    }
    if (stopped()) return fail(QStringLiteral("画面调色已取消。"));
    *output = std::move(result); return true;
}
}
