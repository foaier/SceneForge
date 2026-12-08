#pragma once
#include "waveaudio.h"
#include <array>
#include <atomic>
#include <functional>
#include <vector>

namespace sceneforge::media {
using PcmFrameReader = std::function<QByteArray(qint64, qint64, QString*)>;
using StereoSample = std::array<double, 2>;

// 离线对称低通重采样：补偿滤波延迟，按调用方指定的源范围及相位锚点取样。
class PcmResampler final {
public:
    static constexpr int outputRate = 48000;
    static constexpr int radius = 96;
    explicit PcmResampler(int inputRate);
    bool render(const WaveAudioInfo& format, qint64 sourceFrames, qint64 firstOutputFrame,
                qint64 outputFrames, const PcmFrameReader& readFrames, const std::atomic_bool& cancelled,
                std::vector<StereoSample>* output, QString* error) const;
    // 素材余量以原入点为相位锚点，允许有符号选区；读取范围仍限于完整原件。
    bool renderFromSource(const WaveAudioInfo& format, qint64 sourceFrames, qint64 sourceOrigin,
                qint64 firstOutputFrame, qint64 outputFrames, const PcmFrameReader& readFrames,
                const std::atomic_bool& cancelled, std::vector<StereoSample>* output, QString* error) const;
private:
    int m_inputRate;
    int m_phases = 0;
    std::vector<double> m_coefficients;
};
} // 命名空间 sceneforge::media
