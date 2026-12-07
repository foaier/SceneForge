#pragma once
#include "waveaudio.h"
#include <QVariantMap>
#include <atomic>
#include <functional>

namespace sceneforge::media {
struct WaveStreamResult {
    bool success = false;
    bool cancelled = false;
    bool cleanupFailed = false;
    QString error;
    QString warning;
    qint64 submittedBytes = 0;
    qint64 maximumBufferedBytes = 0;
};
// 临时副本完整校验后才播放；阶段回调 true 为设备播放，false 为播放后的来源复核。
WaveStreamResult playWaveStream(const QString& root, const QVariantMap& asset, const WaveAudioInfo& expected,
    qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled,
    const std::function<void(bool)>& phaseChanged = {});
}
