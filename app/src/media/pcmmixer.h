#pragma once
#include "waveaudio.h"
#include <QList>
#include <atomic>

namespace sceneforge::media {
// 输入是已校验、已裁剪的 PCM 片段；资产身份和文件校验由上层负责。
struct PcmMixInput {
    WaveAudioInfo format;
    QByteArray pcm;
    qint64 startMilliseconds = 0;
    double gain = 1.0;
    bool muted = false;
    bool dialogue = false;
    bool duckForDialogue = false;
};
struct PcmMixResult {
    bool success = false;
    bool cancelled = false;
    QString error;
    WaveAudioInfo format;
    QByteArray pcm;
    double peakBeforeClamp = 0;
    double rmsAfterClamp = 0;
    qint64 clippedSampleCount = 0;
    qint64 overlapFrameCount = 0;
    bool silentOutput = true;
    bool adaptiveDialoguePriority = false;
    qint64 dialoguePriorityFrames = 0;
    double dialoguePeak = 0;
};
// 有界预览采用 48 kHz 双声道 16 位输出；非专业重采样或响度分析器。
PcmMixResult mixPcmPreview(const QList<PcmMixInput>& inputs, const std::atomic_bool& cancelled,
                          double duckGain = 0.25, int duckRampMilliseconds = 20,
                          bool adaptiveDialoguePriority = false);
}
