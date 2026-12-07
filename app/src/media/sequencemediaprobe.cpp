#include "sequencemediaprobe.h"
#include <QElapsedTimer>
#include <QMap>

namespace sceneforge::media {
bool probeSequenceMedia(const SequenceAssetSnapshot& snapshot, const QString& workerPath,
    const std::atomic_bool& cancelled, SequenceDecodedMedia* output, QString* error,
    int timeoutMilliseconds, const std::function<void(int, int)>& progress)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || !snapshot.isPrepared() || timeoutMilliseconds <= 0 || timeoutMilliseconds > 180000)
        return fail(QStringLiteral("剪辑来源尚未封存或探测期限无效。"));
    QElapsedTimer clock; clock.start(); const auto& plan = snapshot.plan();
    QMap<QPair<QString, int>, project::SequenceSource> selected;
    const auto select = [&](const project::SequenceSource& source) {
        const auto key = qMakePair(source.assetId, source.streamIndex);
        if (selected.contains(key) && selected[key] != source) return false;
        selected.insert(key, source); return true;
    };
    for (const auto& track : plan.sequence.videoTracks)
        for (const auto& clip : track.clips)
            if (!select(clip.source)) return fail(QStringLiteral("同一原件媒体流在剪辑中使用了不同探测修订，请先复核来源。"));
    for (const auto& track : plan.sequence.audioTracks)
        for (const auto& clip : track.clips)
            if (!select(clip.source)) return fail(QStringLiteral("同一原件媒体流在剪辑中使用了不同探测修订，请先复核来源。"));
    if (selected.size() > 512) return fail(QStringLiteral("本次选定媒体流超过探测上限。"));
    SequenceDecodedMedia result; result.contextDigest = plan.contextDigest;
    for (const auto& source : selected) {
        if (cancelled.load()) return fail(QStringLiteral("剪辑来源探测已取消。"));
        const int remaining = timeoutMilliseconds - static_cast<int>(clock.elapsed());
        if (remaining <= 0) return fail(QStringLiteral("剪辑来源探测超时。"));
        qint64 size = 0;
        for (const auto& asset : plan.assets) if (asset.id == source.assetId) { size = asset.fileSize; break; }
        DecodedStreamProbe probe;
        const DecodedProbeRequest request{snapshot.assetPath(source.assetId), source.sha256, size, source.streamIndex, remaining};
        if (!probeMediaInWorker(workerPath, request, cancelled, &probe, error)) return false;
        if (probe.revisionId != source.probeRevisionId)
            return fail(QStringLiteral("素材的实际探测修订已变化，请重新核对剪辑入点与出点；没有替换原版本。"));
        for (const auto& track : plan.sequence.videoTracks) for (const auto& clip : track.clips) {
            if (clip.source.assetId != source.assetId || clip.source.streamIndex != source.streamIndex) continue;
            if (probe.mediaType != "video" || !probe.constantFrameRate || !probe.timestampsKnown || !probe.endKnown
                || !probe.continuous || probe.frameRate != clip.sourceRate || probe.frameCount != clip.sourceFrameCount)
                return fail(QStringLiteral("视频片段的固定帧率、实际帧数或连续时间与已保存来源不符。"));
        }
        for (const auto& track : plan.sequence.audioTracks) for (const auto& clip : track.clips) {
            if (clip.source.assetId != source.assetId || clip.source.streamIndex != source.streamIndex) continue;
            if (probe.mediaType != "audio" || !probe.timestampsKnown || !probe.endKnown || !probe.continuous
                || probe.sampleRate != clip.sourceSampleRate || probe.sampleCount != clip.sourceSampleCount)
                return fail(QStringLiteral("声音片段的实际采样范围或连续时间与已保存来源不符；压缩填充不能静默裁掉。"));
        }
        result.sources.append({source.assetId, std::move(probe)});
        if (progress) progress(result.sources.size(), selected.size());
    }
    if (!snapshot.verifyOriginals(cancelled, error)) return false;
    if (cancelled.load()) return fail(QStringLiteral("剪辑来源探测已取消。"));
    if (clock.elapsed() >= timeoutMilliseconds) return fail(QStringLiteral("剪辑来源探测超时。"));
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
