#pragma once
#include "blurframe.h"
namespace sceneforge::media {
struct SharpenSettings { double sigma = 1, amount = 1, threshold = 0, strength = 1; };
// 非锐化遮罩；透明度保持，仅增强超过阈值的显示 RGB 细节。
bool sharpenDisplayFrame(const QImage& input, const SharpenSettings& settings, QImage* output,
    QString* error, const std::atomic_bool* cancelled = nullptr);
} // 命名空间 sceneforge::media
