#include "sequencerendersnapshot.h"
#include "sequencemediasession.h"
#include "../platform/mediatemporarydirectory.h"
#include "../project/visualasset.h"
#include <QUuid>
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QMap>
#include <QSet>
#include <algorithm>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool sha(const QString& value)
{
    return value.size() == 64 && std::all_of(value.cbegin(), value.cend(), [](QChar c) {
        return (c >= u'0' && c <= u'9') || (c >= u'a' && c <= u'f');
    });
}
bool verifyFile(const QString& path, qint64 size, const QString& digest, const std::atomic_bool& cancelled, QString* error)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || file.size() != size) return fail(error, QStringLiteral("剪辑任务副本缺失或长度已变化。"));
    QCryptographicHash hash(QCryptographicHash::Sha256); qint64 read = 0;
    while (!file.atEnd()) {
        if (cancelled.load()) return fail(error, QStringLiteral("剪辑任务副本复核已取消。"));
        const auto bytes = file.read(1024 * 1024);
        if (bytes.isEmpty() || bytes.size() > size - read) return fail(error, QStringLiteral("剪辑任务副本读取失败或超出登记长度。"));
        read += bytes.size(); hash.addData(bytes);
    }
    if (read != size || QString::fromLatin1(hash.result().toHex()) != digest) return fail(error, QStringLiteral("剪辑任务副本摘要已变化。"));
    return true;
}
}
const SequenceRenderSource* findSequenceRenderSource(const SequenceRenderSnapshot& snapshot, const QString& id, int stream)
{
    for (const auto& source : snapshot.sources) if (source.assetId == id && source.probe.streamIndex == stream) return &source;
    return nullptr;
}
bool makeSequenceRenderSnapshot(const SequenceMediaSession& session, SequenceRenderSnapshot* output, QString* error)
{
    if (error) error->clear();
    if (!output || !session.isPrepared()) return fail(error, QStringLiteral("剪辑媒体会话尚未完成。"));
    SequenceRenderSnapshot result{session.plan()->sequence, session.plan()->contextDigest, {}, session.plan()->duckedClipIds, {}};
    result.subtitles = session.plan()->subtitles;
    for (const auto& source : session.decoded().sources) {
        SequenceRenderSource item{source.assetId, session.originalPath(source.assetId), source.probe, {}, {}, {}};
        if (source.probe.mediaType == "audio") {
            const auto* audio = session.audio(source.assetId, source.probe.streamIndex);
            if (!audio) return fail(error, QStringLiteral("剪辑声音缓存未准备。"));
            item.audioPath = audio->path(); item.audioSha256 = audio->sha256(); item.audioFormat = audio->format();
        }
        if (const auto* proxy = session.videoProxy(source.assetId, source.probe.streamIndex))
            item.proxy = SequenceRenderProxy{proxy->path(), proxy->record()};
        result.sources.append(std::move(item));
    }
    for (const auto& asset : session.plan()->images) {
        const auto path = session.imagePath(asset["id"].toString());
        result.images.append({asset["id"].toString(), path, asset["sha256"].toString(), QFileInfo(path).size()});
    }
    if (!validateSequenceRenderSnapshot(result, error)) return false;
    *output = std::move(result); return true;
}
bool validateSequenceRenderSnapshot(const SequenceRenderSnapshot& snapshot, QString* error)
{
    if (error) error->clear();
    if (!project::validateEditSequence(snapshot.sequence, error)) return false;
    if (!validateSequenceSubtitleOverlays(snapshot.subtitles,error)) return false;
    qsizetype previousBinding = -1;
    for (qsizetype i = 0; i < snapshot.subtitles.size(); ++i) {
        const auto& overlay = snapshot.subtitles[i]; const auto& bindings = snapshot.sequence.subtitleBindings;
        const auto found = std::find_if(bindings.cbegin(),bindings.cend(),[&](const auto& b) { return b.id == overlay.bindingId; });
        const auto index = std::distance(bindings.cbegin(),found);
        if (found == bindings.cend() || index <= previousBinding || !found->visible)
            return fail(error,QStringLiteral("字幕合成顺序、显示状态或关联来源无效。"));
        previousBinding = index;
        const auto expected = found->style && found->style->enabled ? *found->style
            : project::defaultSequenceSubtitleStyle(int(snapshot.subtitles.size()-i-1));
        if (overlay.style != expected) return fail(error,QStringLiteral("字幕合成样式与当前剪辑不符。"));
        const auto last = found->startSample + (found->sourceOutMilliseconds-found->sourceInMilliseconds)*48;
        for (const auto& cue : overlay.cues)
            if (cue.firstSample < found->startSample || cue.endSample > last)
                return fail(error,QStringLiteral("字幕合成范围超出已确认的来源映射。"));
    }
    if (snapshot.contextDigest.size() != 32 || snapshot.sources.size() + snapshot.images.size() > 512)
        return fail(error, QStringLiteral("剪辑任务上下文或来源数量无效。"));
    QSet<QPair<QString, int>> used, registered; QMap<QString, QPair<QString, qint64>> originals;
    QMap<QString, QString> assetPaths;
    QSet<QString> cachePaths; qint64 originalBytes = 0, audioBytes = 0, proxyBytes = 0;
    for (const auto& source : snapshot.sources) {
        DecodedStreamProbe checked;
        if (!readDecodedProbe(decodedProbeJson(source.probe), &checked, error)) return false;
        const auto key = qMakePair(source.assetId, source.probe.streamIndex);
        if (registered.contains(key) || !platform::isMediaTemporaryFile(source.originalPath, "media-check"))
            return fail(error, QStringLiteral("剪辑来源重复或不属于已登记的任务副本。"));
        registered.insert(key);
        if (assetPaths.contains(source.assetId) && assetPaths[source.assetId] != source.originalPath)
            return fail(error, QStringLiteral("同一素材的不同流必须来自同一任务原件。"));
        assetPaths.insert(source.assetId, source.originalPath);
        const auto identity = qMakePair(source.probe.sha256, source.probe.fileSize);
        if (originals.contains(source.originalPath) && originals[source.originalPath] != identity)
            return fail(error, QStringLiteral("同一任务原件的身份不一致。"));
        if (!originals.contains(source.originalPath)) { originals.insert(source.originalPath, identity); originalBytes += source.probe.fileSize; }
        const auto& probe = source.probe;
        if (source.proxy) {
            const auto& proxy = *source.proxy; VideoProxyRecord checkedRecord;
            if (probe.mediaType != "video" || !readVideoProxyRecord(videoProxyRecordJson(proxy.record), &checkedRecord, error)
                || proxy.record.assetId != source.assetId || decodedProbeJson(proxy.record.source) != decodedProbeJson(probe)
                || !platform::isMediaTemporaryFile(proxy.path, "video-proxy") || QFileInfo(proxy.path).fileName() != "proxy.mkv"
                || cachePaths.contains(proxy.path)) return fail(error, QStringLiteral("代理读取副本的归属、原件或对应关系无效。"));
            cachePaths.insert(proxy.path); proxyBytes += proxy.record.proxy.fileSize;
        }
        if (probe.mediaType == "audio") {
            const auto& format = source.audioFormat;
            if (!probe.timestampsKnown || !probe.endKnown || !probe.continuous || probe.sampleRate < 8000 || probe.sampleRate > 96000 || probe.channels > 2
                || !sha(source.audioSha256) || cachePaths.contains(source.audioPath)
                || QFileInfo(source.audioPath).fileName() != "decoded.wav"
                || !platform::isMediaTemporaryFile(source.audioPath, "sequence-audio")
                || format.channels != probe.channels || format.sampleRate != probe.sampleRate || format.frameCount != probe.sampleCount
                || !format.floatingPoint || format.bitsPerSample != 32 || format.validBitsPerSample != 0
                || format.frameBytes != probe.channels * 4 || format.dataOffset != 44 || format.dataBytes != probe.sampleCount * probe.channels * 4
                || format.dataBytes + 44 > maximumWaveFileLimit)
                return fail(error, QStringLiteral("剪辑声音缓存的身份、格式、归属或采样范围无效。"));
            cachePaths.insert(source.audioPath); audioBytes += format.dataBytes + 44;
        } else if (!source.audioPath.isEmpty() || !source.audioSha256.isEmpty() || source.audioFormat != WaveAudioInfo{})
            return fail(error, QStringLiteral("视频来源不应携带声音缓存。"));
        if (originalBytes + audioBytes + proxyBytes > 8LL * 1024 * 1024 * 1024)
            return fail(error, QStringLiteral("剪辑任务副本超过累计空间限额。"));
    }
    const auto sourceFor = [&](const project::SequenceSource& requested) {
        const auto* source = findSequenceRenderSource(snapshot, requested.assetId, requested.streamIndex);
        used.insert(qMakePair(requested.assetId, requested.streamIndex));
        if (!source || source->probe.sha256 != requested.sha256 || source->probe.revisionId != requested.probeRevisionId) return static_cast<const SequenceRenderSource*>(nullptr);
        return source;
    };
    QSet<QString> eligibleDucking;
    for (const auto& track : snapshot.sequence.audioTracks) for (const auto& clip : track.clips) {
        const auto* source = sourceFor(clip.source);
        if (!source || source->probe.mediaType != "audio" || source->probe.sampleRate != clip.sourceSampleRate || source->probe.sampleCount != clip.sourceSampleCount)
            return fail(error, QStringLiteral("剪辑声音片段与任务来源不一致。"));
        if (!clip.soundCueId.isEmpty() && !clip.candidateId.isEmpty() && clip.dialogueId.isEmpty()) eligibleDucking.insert(clip.id);
    }
    if (!(snapshot.duckedClipIds - eligibleDucking).isEmpty())
        return fail(error, QStringLiteral("对白避让只能应用于已关联声音候选的片段。"));
    for (const auto& track : snapshot.sequence.videoTracks) for (const auto& clip : track.clips) {
        const auto* source = sourceFor(clip.source);
        if (!source || source->probe.mediaType != "video" || !source->probe.constantFrameRate || !source->probe.continuous
            || !source->probe.timestampsKnown || !source->probe.endKnown || source->probe.frameRate != clip.sourceRate || source->probe.frameCount != clip.sourceFrameCount)
            return fail(error, QStringLiteral("剪辑视频片段与任务来源不一致。"));
    }
    QMap<QString, const SequenceRenderImage*> images; QSet<QString> imagePaths, usedImages;
    for (const auto& source : snapshot.images) {
        const QUuid id(source.assetId);
        if (id.isNull() || id.toString(QUuid::WithoutBraces) != source.assetId || images.contains(source.assetId)
            || !sha(source.sha256) || source.fileSize <= 0 || source.fileSize > project::maximumVisualImageBytes
            || !platform::isMediaTemporaryFile(source.path, "media-check")
            || imagePaths.contains(source.path) || originals.contains(source.path))
            return fail(error, QStringLiteral("图片任务来源的身份、路径、摘要或长度无效。"));
        images.insert(source.assetId, &source); imagePaths.insert(source.path); originalBytes += source.fileSize;
    }
    if (originalBytes + audioBytes + proxyBytes > 8LL * 1024 * 1024 * 1024) return fail(error, QStringLiteral("剪辑图片及媒体副本超过累计限额。"));
    for (const auto& track : snapshot.sequence.graphicTracks) for (const auto& clip : track.clips) if (clip.image) {
        const auto* image = images.value(clip.image->assetId, nullptr);
        if (!image || image->sha256 != clip.image->sha256) return fail(error, QStringLiteral("图片片段与任务原图不一致。"));
        usedImages.insert(clip.image->assetId);
    }
    if (used != registered || usedImages != QSet<QString>(images.keyBegin(), images.keyEnd()))
        return fail(error, QStringLiteral("剪辑任务包含缺失或未使用的来源。"));
    return true;
}
bool verifySequenceRenderSources(const SequenceRenderSnapshot& snapshot, const std::atomic_bool& cancelled, QString* error)
{
    if (!validateSequenceRenderSnapshot(snapshot, error)) return false;
    QSet<QString> verified;
    for (const auto& source : snapshot.sources) {
        if (source.proxy && !verifyFile(source.proxy->path, source.proxy->record.proxy.fileSize, source.proxy->record.proxy.sha256, cancelled, error)) return false;
        if (!verified.contains(source.originalPath)) {
            if (!verifyFile(source.originalPath, source.probe.fileSize, source.probe.sha256, cancelled, error)) return false;
            verified.insert(source.originalPath);
        }
        if (source.probe.mediaType == "audio") {
            WaveAudioInfo actual;
            if (!probeWaveAudio(source.audioPath, &actual, error, maximumWaveFileLimit)) return false;
            if (actual != source.audioFormat) return fail(error, QStringLiteral("剪辑声音缓存格式已变化。"));
            if (!verifyFile(source.audioPath, actual.dataBytes + 44, source.audioSha256, cancelled, error)) return false;
        }
    }
    for (const auto& source : snapshot.images)
        if (!verifyFile(source.path, source.fileSize, source.sha256, cancelled, error)) return false;
    return !cancelled.load() || fail(error, QStringLiteral("剪辑任务复核已取消。"));
}
}
