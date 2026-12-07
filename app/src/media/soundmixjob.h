#pragma once
#include "pcmmixrenderer.h"
#include <QVariantMap>

namespace sceneforge::media {
QVariantMap soundMixReport(const PcmMixResult& mix, qint64 firstFrame);
struct SoundMixPlaybackResult {
    bool success = false;
    bool cancelled = false;
    bool cleanupFailed = false;
    QString error;
    PcmMixResult analysis;
};
struct SoundMixCallbacks {
    std::function<void()> progress;
    std::function<void(const PcmMixResult&)> rendered;
    std::function<void(bool)> playbackChanged;
};
SoundMixPlaybackResult playSoundMix(const QString& root, const QVariantMap& plan, qint64 firstFrame, qint64 endFrame,
    const std::atomic_bool& cancelled, const SoundMixCallbacks& callbacks = {});
}
