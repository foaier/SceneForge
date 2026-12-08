#pragma once
#include "decodedmediaprobe.h"
#include "videoproxyrecord.h"
#include "waveaudio.h"
#include "sequencesubtitleoverlay.h"
#include "../project/editsequence.h"
#include <QList>
#include <QSet>
#include <memory>
#include <optional>

namespace sceneforge::media {
class SequenceMediaSession;
struct SequenceRenderProxy {
    QString path;
    VideoProxyRecord record;
};
struct SequenceRenderSource {
    QString assetId, originalPath;
    DecodedStreamProbe probe;
    QString audioPath, audioSha256;
    WaveAudioInfo audioFormat;
    std::optional<SequenceRenderProxy> proxy{};
};
struct SequenceRenderImage {
    QString assetId, path, sha256;
    qint64 fileSize = 0;
};
// 仅为独立引擎传递剪辑和任务副本；不携带剧本、授权正文或作品数据库路径。
struct SequenceRenderSnapshot {
    project::EditSequenceDraft sequence;
    QByteArray contextDigest;
    QList<SequenceRenderSource> sources;
    QSet<QString> duckedClipIds;
    QList<SequenceRenderImage> images{};
    QList<SequenceSubtitleOverlay> subtitles{};
};
bool makeSequenceRenderSnapshot(const SequenceMediaSession& session, SequenceRenderSnapshot* output, QString* error);
bool validateSequenceRenderSnapshot(const SequenceRenderSnapshot& snapshot, QString* error);
bool verifySequenceRenderSources(const SequenceRenderSnapshot& snapshot, const std::atomic_bool& cancelled, QString* error);
const SequenceRenderSource* findSequenceRenderSource(const SequenceRenderSnapshot& snapshot, const QString& assetId, int stream);
bool encodeSequenceRenderSnapshot(const SequenceRenderSnapshot& snapshot, QByteArray* output, QString* error);
bool decodeSequenceRenderSnapshot(const QByteArray& bytes, SequenceRenderSnapshot* output, QString* error);
}
