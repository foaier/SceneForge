#pragma once
#include <QImage>
#include <QString>
#include <atomic>

namespace sceneforge::media {
struct BlurSettings { double sigma = 2, strength = 1; };
// 三次可分离盒式滤波近似高斯；对预乘 alpha 的显示数值处理，避免透明边缘混入隐藏颜色。
bool blurDisplayFrame(const QImage& input, const BlurSettings& settings, QImage* output,
    QString* error, const std::atomic_bool* cancelled = nullptr);
} // 命名空间 sceneforge::media
