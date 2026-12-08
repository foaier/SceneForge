#pragma once
#include <QImage>
#include <QString>
#include <array>
#include <atomic>
#include <cstdint>
#include <vector>

namespace sceneforge::media {
struct DisplayScopes {
    // R、G、B 和显示亮度，各 256 桶；不将显示编码亮度冒充原生 HDR 信号或 IRE。
    std::array<std::array<std::uint64_t, 256>, 4> histogram{};
    int columns = 0;
    std::uint64_t pixels = 0;
    // 按列存放 256 桶亮度密度。分析全部输入像素，不随机抽样。
    std::vector<std::uint64_t> waveform;
    bool operator==(const DisplayScopes&) const = default;
};
// 对已转换的显示帧计算 RGB／亮度直方图和亮度波形；透明像素按黑色背景显示。
bool analyzeDisplayScopes(const QImage& input, int requestedColumns, DisplayScopes* output,
    QString* error, const std::atomic_bool* cancelled = nullptr);
}
