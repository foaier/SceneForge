#pragma once
#include "waveaudio.h"
#include <array>
#include <atomic>
#include <functional>
#include <vector>

namespace sceneforge::media {
using PcmFrameReader = std::function<QByteArray(qint64, qint64, QString*)>;
using StereoSample = std::array<double, 2>;

// 离线对称低通重采样：补偿滤波延迟，坐标始终相对于所选源片段。
class PcmResampler final {
public:
    static constexpr int outputRate = 48000;
    static constexpr int radius = 96;
    explicit PcmResampler(int inputRate);
    bool render(const WaveAudioInfo& format, qint64 sourceFrames, qint64 firstOutputFrame,
                qint64 outputFrames, const PcmFrameReader& readFrames, const std::atomic_bool& cancelled,
                std::vector<StereoSample>* output, QString* error) const;
private:
    int m_inputRate;
    int m_phases = 0;
    std::vector<double> m_coefficients;
};
} // 命名空间 sceneforge::media
