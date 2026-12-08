#include "framecolorsample.h"
#include <QColorSpace>
#include <algorithm>
#include <cmath>

namespace sceneforge::media {
bool sampleDisplayColor(const QImage& input, QRectF region, FrameColorSample* output,
    QString* error, const std::atomic_bool* cancelled)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || input.isNull() || input.format() != QImage::Format_RGBA64
        || input.width() > 8192 || input.height() > 8192 || qint64(input.width()) * input.height() > 16LL * 1024 * 1024
        || (input.colorSpace().isValid() && input.colorSpace() != QColorSpace(QColorSpace::SRgb)))
        return fail(QStringLiteral("取色需要已转换的 16 位 sRGB 画面。"));
    if (!std::isfinite(region.x()) || !std::isfinite(region.y()) || !std::isfinite(region.width()) || !std::isfinite(region.height())
        || region.x() < 0 || region.y() < 0 || region.width() <= 0 || region.height() <= 0
        || region.right() > 1 || region.bottom() > 1)
        return fail(QStringLiteral("取色区域须位于画面内且宽高大于零。"));
    const int left = int(std::floor(region.x() * input.width())), top = int(std::floor(region.y() * input.height()));
    const int right = std::min(input.width(), int(std::ceil(region.right() * input.width())));
    const int bottom = std::min(input.height(), int(std::ceil(region.bottom() * input.height())));
    FrameColorSample result; result.pixels = QRect(left, top, right - left, bottom - top);
    std::array<quint64, 3> sums{}; quint64 alpha = 0;
    for (int y = top; y < bottom; ++y) {
        if (cancelled && cancelled->load()) return fail(QStringLiteral("区域取色已取消。"));
        const auto* row = reinterpret_cast<const QRgba64*>(input.constScanLine(y));
        for (int x = left; x < right; ++x) {
            const auto pixel = row[x]; if (!pixel.alpha()) continue;
            const quint64 weight = pixel.alpha(); alpha += weight; ++result.visiblePixels;
            sums[0] += pixel.red() * weight; sums[1] += pixel.green() * weight; sums[2] += pixel.blue() * weight;
        }
    }
    if (cancelled && cancelled->load()) return fail(QStringLiteral("区域取色已取消。"));
    if (!alpha) return fail(QStringLiteral("取色区域没有可见像素，请选择其他区域。"));
    for (size_t channel = 0; channel < result.color.size(); ++channel) result.color[channel] = double(sums[channel]) / double(alpha) / 65535.;
    *output = result; return true;
}
} // 命名空间 sceneforge::media
