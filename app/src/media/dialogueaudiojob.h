#pragma once
#include "waveaudio.h"
#include "../project/projectdraft.h"
#include <atomic>

namespace sceneforge::media {
struct DialogueAudioJobResult {
    bool success = false;
    bool streamed = false;
    bool playbackCleanupFailed = false;
    QString error;
    QString warning;
    project::MediaAssetDraft asset;
    WaveAudioInfo format;
    QByteArray pcm;
};
DialogueAudioJobResult importDialogueRecording(const QString& root, const QString& source, const std::atomic_bool& cancelled);
DialogueAudioJobResult importSoundRecording(const QString& root, const QString& source, const std::atomic_bool& cancelled);
DialogueAudioJobResult readRecordingFrames(const QString& root, const QVariantMap& asset,
    const WaveAudioInfo& expected, qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled);
bool removeUnregisteredRecording(const QString& root, const project::MediaAssetDraft& asset);
} // 命名空间 sceneforge::media
