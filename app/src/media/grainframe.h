#pragma once
#include <QImage>
#include <QString>
#include <atomic>
#include <cstdint>

namespace sceneforge::media {
struct GrainSettings {
    double amount = .05, size = 1, strength = 1;
    bool colored = false;
    std::uint64_t seed = 0;
    qint64 frame = 0;
};
// 用效果身份、原素材帧和坐标生成确定性颗粒；随机定位、重复预览及不同工作进程得到相同结果。
bool grainDisplayFrame(const QImage& input, const GrainSettings& settings, QImage* output,
    QString* error, const std::atomic_bool* cancelled = nullptr);
} // 命名空间 sceneforge::media
