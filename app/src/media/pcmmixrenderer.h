#pragma once
#include "pcmmixer.h"
#include "pcmresampler.h"
#include <functional>

namespace sceneforge::media {
inline constexpr int pcmMixSampleRate = PcmResampler::outputRate;
inline constexpr qint64 maximumMixOutputBytes = 2LL * 1024 * 1024 * 1024;
inline constexpr qint64 maximumMixPreparedBytes = 2LL * 1024 * 1024 * 1024;
struct PcmMixSource {
    WaveAudioInfo format;
    qint64 sourceFrames = 0;
    qint64 startMilliseconds = 0;
    double gain = 1;
    bool muted = false;
    bool dialogue = false;
    bool duckForDialogue = false;
    // 帧坐标相对于所选输入片段；读取失败须返回空数据并说明原因。
    std::function<QByteArray(qint64, qint64, QString*)> readFrames;
};
qint64 pcmMixDurationFrames(const QList<PcmMixSource>& sources, QString* error);
// 分块只改变存储方式；重采样相位、对白避让和统计始终使用范围内的绝对输出帧坐标。
PcmMixResult renderPcmMixBlocks(const QList<PcmMixSource>& sources, qint64 firstFrame, qint64 endFrame,
    const std::function<bool(const QByteArray&, QString*)>& writeBlock, const std::atomic_bool& cancelled,
    double duckGain = 0.25, int duckRampMilliseconds = 20, int blockFrames = 4800,
    bool adaptiveDialoguePriority = false);
} // 命名空间 sceneforge::media
