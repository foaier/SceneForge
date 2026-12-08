#pragma once
#include <QImage>
#include <QSize>
#include <QString>
#include <atomic>

namespace sceneforge::media {
struct StillImageFacts {
    QString format, sourceColor;
    QSize encodedSize, orientedSize;
    bool colorAssumed = false, hasAlpha = false;
    int orientation = 0;
    bool operator==(const StillImageFacts&) const = default;
};
struct StillImageFrame {
    StillImageFacts facts;
    QImage image; // 已应用方向、转为 sRGB 的 RGBA64，保持透明度和宽高比。
};
// 在后台读取有界的完整字节并核验摘要，再解码同一份字节，避免核验后文件变化。
// 缺少有效色彩描述时须显式允许按 sRGB 解释；不修改原件或伪造其色彩标签。
// 空尺寸表示保留原尺寸，非空尺寸表示等比缩小到框内，不放大。
bool decodeStillImage(const QString& path, const QString& sha256, bool allowUntaggedSRgb,
    QSize maximumDisplaySize, const std::atomic_bool& cancelled, StillImageFrame* output, QString* error);
} // 命名空间 sceneforge::media
