#pragma once
#include <QImage>
#include <QString>
#include <array>
#include <atomic>

namespace sceneforge::media {
struct ChromaKeySettings {
    // 输入为完成色彩转换的 sRGB 数值；距离采用归一化 RGB 距离，允许非绿色的背景取色。
    std::array<double, 3> color{0, 1, 0};
    double similarity = .12, softness = .1, spill = 0, strength = 1;
    // 负值收缩前景，正值扩展前景；羽化和边缘半径都按实际处理画面的像素计算。
    int edgeRadius = 0, featherRadius = 0;
};
bool validChromaKeySettings(const ChromaKeySettings& settings);
// 非破坏抠像：输出普通 RGBA64；失败或取消保留接收对象，不改原图和原有透明像素的隐藏 RGB。
bool keyDisplayFrame(const QImage& input, const ChromaKeySettings& settings,
    QImage* output, QString* error, const std::atomic_bool* cancelled = nullptr);
} // 命名空间 sceneforge::media
