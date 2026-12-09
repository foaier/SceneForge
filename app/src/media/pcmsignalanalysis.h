#pragma once
#include "waveaudio.h"
#include <QVariantMap>
#include <atomic>
#include <functional>

namespace sceneforge::media {
struct SignalAnalysisResult {
    bool success = false;
    QString error;
    QVariantMap report;
};
// 读取已校验的 PCM 副本，分块测量源片段；不混音、不改增益，也不判定语音内容。
SignalAnalysisResult analyzePcmSignal(const QString& path, const WaveAudioInfo& expected,
    qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled,
    const std::function<void(int)>& progress = {});
// Analyze an isolated raw PCM render (for example the verified timeline mix), without a WAV header.
SignalAnalysisResult analyzeRawPcmSignal(const QString& path, const WaveAudioInfo& format,
    const std::atomic_bool& cancelled, const std::function<void(int)>& progress = {});
}
