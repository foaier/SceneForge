#pragma once
#include <QImage>
#include <QRectF>
#include <QString>
#include <array>
#include <atomic>

namespace sceneforge::media {
struct FrameColorSample {
    std::array<double, 3> color{};
    QRect pixels;
    qint64 visiblePixels = 0;
    bool operator==(const FrameColorSample&) const = default;
};
// 画幅比例区域向外取整至像素；按 alpha 加权显示 RGB，忽略完全透明像素。
// 仅对传入帧采样；调用者须核对参照身份，不能把旧帧的取色应用到新选区。
bool sampleDisplayColor(const QImage& input, QRectF region, FrameColorSample* output,
    QString* error, const std::atomic_bool* cancelled = nullptr);
} // 命名空间 sceneforge::media
