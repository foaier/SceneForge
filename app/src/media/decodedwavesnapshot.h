#pragma once
#include "decodedmediaprobe.h"
#include "waveaudio.h"
#include <memory>

namespace sceneforge::platform { class MediaTemporaryDirectory; }
namespace sceneforge::media {
// 一次任务的浮点声音副本，沿用原始采样坐标；不持久保存到作品，不替换候选原件。
class DecodedWaveSnapshot final {
public:
    DecodedWaveSnapshot();
    ~DecodedWaveSnapshot();
    DecodedWaveSnapshot(const DecodedWaveSnapshot&) = delete;
    DecodedWaveSnapshot& operator=(const DecodedWaveSnapshot&) = delete;
    bool prepare(const QString& workerPath, const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
        const std::atomic_bool& cancelled, QString* error, qint64 maximumBytes = 1024LL * 1024 * 1024);
    bool isPrepared() const { return bool(m_directory); }
    QString path() const;
    WaveAudioInfo format() const { return m_format; }
    DecodedStreamProbe source() const { return m_source; }
    QString sha256() const { return m_sha256; }
private:
    std::unique_ptr<platform::MediaTemporaryDirectory> m_directory;
    WaveAudioInfo m_format;
    DecodedStreamProbe m_source;
    QString m_sha256;
};
} // 命名空间 sceneforge::media
