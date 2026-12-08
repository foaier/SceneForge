#pragma once
#include <QImage>
#include <QString>
#include <array>
#include <atomic>

namespace sceneforge::media {
// 已完成素材色彩转换的普通显示空间；色温／色调是相对偏移，不冒充相机开尔文读数。
struct ColorGradeSettings {
    double exposure = 0, temperature = 0, tint = 0;
    double contrast = 1, saturation = 1;
    std::array<double, 3> balance{1, 1, 1};
    // 主 RGB 曲线的输入位置固定为 25%、50%、75%，黑白端点保持 0 和 1。
    std::array<double, 3> curve{.25, .5, .75};
    double strength = 1;
    bool operator==(const ColorGradeSettings&) const = default;
};
bool validColorGradeSettings(const ColorGradeSettings& settings);
// 不改原图或 alpha。失败／取消保留接收对象；调色发生在 HDR→SDR 显示转换之后。
bool gradeDisplayFrame(const QImage& input, const ColorGradeSettings& settings,
    QImage* output, QString* error, const std::atomic_bool* cancelled = nullptr);
}
