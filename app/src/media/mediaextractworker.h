#pragma once
#include "decodedmediaprobe.h"
#include "../platform/mediatemporarydirectory.h"
#include <QJsonObject>

namespace sceneforge::media {
// 持有独立工作目录，直到调用方审阅并发布提取结果。
class MediaExtractionArtifact final {
public:
    bool prepareFrame(const QString& worker, const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
        qint64 frameIndex, const std::atomic_bool& cancelled, QString* error);
    bool prepareAudio(const QString& worker, const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
        const std::atomic_bool& cancelled, QString* error);
    QString path() const;
    QString sha256() const { return m_sha256; }
    qint64 fileSize() const { return m_fileSize; }
    QString kind() const { return m_kind; }
private:
    std::unique_ptr<platform::MediaTemporaryDirectory> m_directory;
    QString m_fileName, m_sha256, m_kind;
    qint64 m_fileSize = 0;
};

// 经完整摘要核验后以同目录独占暂存方式发布；不覆盖现有路径。
bool publishMediaExtraction(const MediaExtractionArtifact& artifact, const QString& destination,
    qint64 maximumBytes, const QJsonObject& provenance, const std::atomic_bool& cancelled, QString* error);
} // namespace sceneforge::media
