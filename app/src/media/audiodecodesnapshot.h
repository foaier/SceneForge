#pragma once
#include "waveaudio.h"
#include "../platform/mediatemporarydirectory.h"
#include <QVariantMap>
#include <atomic>

namespace sceneforge::media {
// 单次试听的已校验原件和可选解码副本，析构时一起清理。
class AudioDecodeSnapshot {
public:
    AudioDecodeSnapshot();
    bool prepare(const QString& root, const QVariantMap& asset, const std::atomic_bool& cancelled, QString* error);
    bool verifySource(const std::atomic_bool& cancelled, QString* error) const;
    QString pcmPath() const { return m_pcmPath; }
    WaveAudioInfo format() const { return m_format; }
private:
    platform::MediaTemporaryDirectory m_directory;
    QString m_root, m_sourcePath, m_pcmPath;
    QVariantMap m_asset;
    WaveAudioInfo m_format;
};
}
