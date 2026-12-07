#pragma once
#include "dialogueaudiojob.h"
#include "../platform/nativespeech.h"
#include "../platform/mediatemporarydirectory.h"
#include <memory>

namespace sceneforge::media {
struct SpeechPreview {
    std::shared_ptr<platform::MediaTemporaryDirectory> directory;
    QString path;
    QString sha256;
    qint64 bytes = 0;
    WaveAudioInfo format;
    QVariantMap provenance;
    QString error;
};
SpeechPreview generateSpeechPreview(const platform::NativeSpeechVoice& voice, const QString& text, int rate, const std::atomic_bool& cancelled, const QVariantMap& plan = {});
DialogueAudioJobResult retainSpeechPreview(const QString& root, const SpeechPreview& preview, const std::atomic_bool& cancelled);
DialogueAudioJobResult readSpeechPreview(const SpeechPreview& preview, const std::atomic_bool& cancelled);
}
