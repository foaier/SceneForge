#include "transitionframe.h"

#include <QColorSpace>
#include <algorithm>

namespace sceneforge::media {
namespace {
QRgba64 mix(QRgba64 a, QRgba64 b, std::int64_t weight, std::int64_t total)
{
    if (weight == 0) return a;
    if (weight == total) return b;
    const auto left = std::int64_t(a.alpha()) * (total - weight);
    const auto right = std::int64_t(b.alpha()) * weight;
    const auto alpha = left + right;
    if (!alpha) return QRgba64::fromRgba64(0, 0, 0, 0);
    const auto channel = [&](quint16 first, quint16 last) {
        return quint16((first * left + last * right + alpha / 2) / alpha);
    };
    return QRgba64::fromRgba64(channel(a.red(), b.red()), channel(a.green(), b.green()),
        channel(a.blue(), b.blue()), quint16((alpha + total / 2) / total));
}
bool validStyle(VideoTransitionStyle style)
{
    switch (style) {
    case VideoTransitionStyle::Dissolve: case VideoTransitionStyle::FadeThroughBlack:
    case VideoTransitionStyle::WipeLeft: case VideoTransitionStyle::WipeRight:
    case VideoTransitionStyle::WipeUp: case VideoTransitionStyle::WipeDown: return true;
    }
    return false;
}
}

bool mixTransitionFrames(const QImage& before, const QImage& after, VideoTransitionStyle style,
                         std::int64_t frame, std::int64_t frameCount, QImage* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || before.isNull() || after.isNull() || before.size() != after.size()
        || before.format() != QImage::Format_RGBA64 || after.format() != QImage::Format_RGBA64
        || before.colorSpace() != after.colorSpace() || !validStyle(style)
        || frameCount < 2 || frameCount > 86400LL * 240 || frame < 0 || frame >= frameCount)
        return fail(QStringLiteral("转场需要同尺寸、同显示色彩的 16 位画面，以及至少两帧的有效范围。"));
    // 端点直接共享只读像素；后续 QImage 写入会分离，不会改变原始画面。
    if (frame == 0 || frame == frameCount - 1) { *output = frame == 0 ? before : after; return true; }
    QImage result(before.size(), QImage::Format_RGBA64);
    if (result.isNull()) return fail(QStringLiteral("无法分配转场结果画面。"));
    result.setColorSpace(before.colorSpace());
    const auto span = frameCount - 1;
    const auto black = QRgba64::fromRgba64(0, 0, 0, 65535);
    for (int y = 0; y < result.height(); ++y) {
        const auto* a = reinterpret_cast<const QRgba64*>(before.constScanLine(y));
        const auto* b = reinterpret_cast<const QRgba64*>(after.constScanLine(y));
        auto* row = reinterpret_cast<QRgba64*>(result.scanLine(y));
        for (int x = 0; x < result.width(); ++x) {
            if (style == VideoTransitionStyle::FadeThroughBlack) {
                row[x] = frame * 2 <= span ? mix(a[x], black, frame * 2, span)
                                         : mix(black, b[x], frame * 2 - span, span);
                continue;
            }
            auto weight = frame;
            // 遮挡边界按像素覆盖率计算：首尾完整，中间只混合边界像素。
            if (style == VideoTransitionStyle::WipeRight) weight = frame * result.width() - std::int64_t(x) * span;
            if (style == VideoTransitionStyle::WipeLeft) weight = frame * result.width() - std::int64_t(result.width() - 1 - x) * span;
            if (style == VideoTransitionStyle::WipeDown) weight = frame * result.height() - std::int64_t(y) * span;
            if (style == VideoTransitionStyle::WipeUp) weight = frame * result.height() - std::int64_t(result.height() - 1 - y) * span;
            row[x] = mix(a[x], b[x], std::clamp<std::int64_t>(weight, 0, span), span);
        }
    }
    *output = std::move(result); return true;
}

} // 命名空间 sceneforge::media
