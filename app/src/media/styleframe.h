#pragma once
#include <QImage>
#include <QString>
#include <atomic>
namespace sceneforge::media {
struct StyleSettings { QString mode = "monochrome"; double levels = 8, strength = 1; };
// 显示画面风格：黑白、棕褐、色阶化；保持原 alpha 和透明像素的隐藏颜色。
bool styleDisplayFrame(const QImage& input, const StyleSettings& settings, QImage* output,
    QString* error, const std::atomic_bool* cancelled = nullptr);
} // 命名空间 sceneforge::media
