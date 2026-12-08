#pragma once
#include "decodedwavesnapshot.h"
#include "sequencemediaprobe.h"
#include "storedvideoproxysnapshot.h"

namespace sceneforge::media {
struct SequencePreparationLimits {
    SequenceSnapshotLimits originals;
    qint64 maximumAudioBytes = 4LL * 1024 * 1024 * 1024;
    qint64 maximumTemporaryBytes = 8LL * 1024 * 1024 * 1024;
    int timeoutMilliseconds = 300000;
    bool useVideoProxies = false;
};
// 一个版本的一次只读媒体会话；完整准备后不可改绑，所有消费者必须保持会话存活。
class SequenceMediaSession final {
public:
    SequenceMediaSession();
    ~SequenceMediaSession();
    SequenceMediaSession(const SequenceMediaSession&) = delete;
    SequenceMediaSession& operator=(const SequenceMediaSession&) = delete;
    bool prepare(const project::ProjectInfo& project, const project::ProjectDraft& draft, const QString& versionId,
        const QString& workerPath, const std::atomic_bool& cancelled, QString* error,
        SequencePreparationLimits limits = {}, const std::function<void(const QString&, int, int)>& progress = {});
    bool isPrepared() const { return bool(m_originals); }
    bool matchesContext(const project::ProjectInfo& project, const project::ProjectDraft& draft) const;
    bool verifySources(const std::atomic_bool& cancelled, QString* error) const;
    const project::SequenceInputPlan* plan() const;
    const SequenceDecodedMedia& decoded() const { return m_decoded; }
    QString originalPath(const QString& assetId) const;
    QString imagePath(const QString& assetId) const;
    const DecodedWaveSnapshot* audio(const QString& assetId, int streamIndex) const;
    qint64 audioBytes() const { return m_audioBytes; }
    const StoredVideoProxySnapshot* videoProxy(const QString& assetId, int streamIndex) const;
    qint64 videoProxyBytes() const { return m_videoProxyBytes; }
private:
    struct AudioSource {
        QString assetId;
        int streamIndex = -1;
        std::unique_ptr<DecodedWaveSnapshot> cache;
    };
    std::unique_ptr<SequenceAssetSnapshot> m_originals;
    SequenceDecodedMedia m_decoded;
    std::vector<AudioSource> m_audio;
    std::vector<std::unique_ptr<StoredVideoProxySnapshot>> m_videoProxies;
    qint64 m_audioBytes = 0;
    qint64 m_videoProxyBytes = 0;
};
} // 命名空间 sceneforge::media
