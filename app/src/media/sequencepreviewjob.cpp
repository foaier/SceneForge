#include "sequencepreviewjob.h"
#include "sequencepicturesnapshot.h"
#include "sequencemixsnapshot.h"
#include "sequencecompatibility.h"
#include "../platform/pcmaudiostream.h"
#include <QColorSpace>
#include <QFile>
#include <algorithm>
#include <vector>

namespace sceneforge::media {
SequencePreviewResult playSequencePreview(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& version, const SequencePreviewPlan& plan, const SequencePreviewWorkers& workers,
    const std::atomic_bool& cancelled, const std::atomic_bool& paused, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged, const QString& cacheRoot, SequencePreviewNavigation* navigation, const QString& compatibilityConsent,
    bool useVideoProxies)
{
    SequencePreviewResult result;
    bool keepCompatibility = false;
    const auto fail = [&] {
        frames->clear();
        // 开始处理后若原件变化或任务失败，先前兼容报告不能继续作为有效结果展示。
        if (!keepCompatibility) result.report.clear();
        return result;
    };
    const auto selected = std::find_if(draft.editSequences.cbegin(), draft.editSequences.cend(), [&](const auto& s) { return s.versionId == version; });
    SequencePreviewPlan checked;
    if (selected == draft.editSequences.cend()
        || !makeSequencePreviewPlan(*selected, plan.firstFrame, plan.endFrame, plan.maximumDimension, &checked, &result.error, plan.multicamGroupId)
        || checked != plan) {
        result.error = QStringLiteral("预览范围或规格已变化，请重新确认。"); return fail();
    }
    auto session = std::make_shared<SequenceMediaSession>();
    SequencePreparationLimits limits; limits.useVideoProxies = useVideoProxies;
    if (!session->prepare(project, draft, version, workers.probe, cancelled, &result.error, limits,
        [&](const QString&, int, int) { phaseChanged("preparing"); })) return fail();
    const auto& sequence = session->plan()->sequence;
    const auto compatibility = sequenceCompatibilityReview(*session, plan);
    result.report.insert("compatibility", compatibility);
    if (!compatibility.value("allowed").toBool()) {
        keepCompatibility = true;
        result.error = QStringLiteral("存在待确认或不支持的素材，未开始画面／混音处理。请查看各来源的具体限制并另存兼容副本。 "); return fail();
    }
    if (compatibility.value("requiresConfirmation").toBool() && compatibility.value("digest").toString() != compatibilityConsent) {
        keepCompatibility = true;
        result.supportConfirmationNeeded = true;
        result.error = QStringLiteral("本次预览包含有限支持的素材，请先查看并确认限制。尚未开始画面转换或混音播放。 "); return fail();
    }
    SequenceMixSnapshot mix;
    phaseChanged("preparing");
    if (!mix.prepare(workers.mix, session, plan.firstSample, plan.endSample, cancelled, &result.error,
        180000, maximumSequencePreviewBytes, plan.multicamGroupId)) return fail();
    std::vector<std::unique_ptr<SequencePictureSnapshot>> pictures;
    SequencePictureCacheOptions cache; cache.root = cacheRoot;
    if (!cacheRoot.isEmpty()) cache.rendererDigest = sequenceRendererDigest(workers.picture, cancelled);
    QVariantMap cacheCounts{{"hit", 0}, {"stored", 0}, {"rebuilt", 0}, {"unavailable", 0}, {"disabled", 0}};
    const qint64 frameBytes = qint64(plan.displaySize.width()) * plan.displaySize.height() * 8;
    const auto blockFrames = std::min(maximumSequencePictureFrames, maximumSequencePictureBytes / frameBytes);
    for (auto first = plan.firstFrame; first < plan.endFrame; first += blockFrames) {
        phaseChanged("preparing");
        auto block = std::make_unique<SequencePictureSnapshot>();
        if (!block->prepare(workers.picture, session, first, std::min(plan.endFrame, first + blockFrames), cancelled,
            &result.error, 180000, maximumSequencePictureBytes, plan.displaySize, cache, plan.multicamGroupId)) return fail();
        cacheCounts[block->cacheState()] = cacheCounts[block->cacheState()].toInt() + 1;
        pictures.push_back(std::move(block));
    }
    if (!mix.verifySources(cancelled, &result.error) || cancelled.load()) return fail();
    QFile pcm(mix.path());
    if (!pcm.open(QIODevice::ReadOnly) || pcm.size() != mix.receipt().byteCount) {
        result.error = QStringLiteral("序列声音副本缺失或长度变化。"); return fail();
    }
    const FrameTime clock(sequence.frameRate); qint64 lastFrame = -1, displayed = 0, skipped = 0;
    QImage image; qint64 playbackStartSample = plan.firstSample;
    const auto publish = [&](qint64 played) {
        if (cancelled.load()) return false;
        const auto sample = std::min(plan.endSample - 1, playbackStartSample + played);
        const auto position = clock.frameAtSample(sample, 48000);
        if (position != lastFrame) {
            SequenceVideoFrame frame;
            const auto index = (position - plan.firstFrame) / blockFrames;
            if (!pictures[size_t(index)]->readFrame(position, cancelled, &frame, &result.error)) return false;
            static_assert(Q_BYTE_ORDER == Q_LITTLE_ENDIAN);
            image = QImage(reinterpret_cast<const uchar*>(frame.rgba64.constData()), frame.width, frame.height,
                frame.width * 8, QImage::Format_RGBA64).copy();
            if (image.isNull()) { result.error = QStringLiteral("无法为序列画面分配显示缓冲。"); return false; }
            image.setColorSpace(QColorSpace::SRgb);
            if (lastFrame >= 0 && position > lastFrame + 1) skipped += position - lastFrame - 1;
            lastFrame = position; ++displayed;
        }
        frames->publish(image, (playbackStartSample + played) * 10000000 / 48000, false, position); return true;
    };
    qint64 nextFrame = plan.firstFrame, totalPlayed = 0, seeks = 0, fullPasses = 0;
    while (!cancelled.load()) {
        if (navigation) {
            const auto requested = navigation->requestedFrame.exchange(-1);
            if (requested >= 0) { nextFrame = requested; ++seeks; }
        }
        if (nextFrame < plan.firstFrame || nextFrame >= plan.endFrame) {
            result.error = QStringLiteral("定位超出本次已准备的预览区间。"); return fail();
        }
        playbackStartSample = clock.sampleAt(nextFrame, 48000);
        if (!pcm.seek((playbackStartSample - plan.firstSample) * mix.format().frameBytes)) {
            result.error = QStringLiteral("无法定位序列声音副本。"); return fail();
        }
        lastFrame = -1;
        if (!publish(0)) return fail();
        const auto played = platform::streamPcmAudio(mix.format(), plan.endSample - playbackStartSample,
            [&](char* buffer, qint64 count) { return pcm.read(buffer, count); }, cancelled,
            [&] { phaseChanged(paused.load() ? "paused" : "playing"); }, publish, &paused, 5,
            [&] { return navigation && navigation->requestedFrame.load() >= 0; });
        totalPlayed += played.playedFrames;
        result.cleanupFailed = played.cleanupFailed;
        if (played.cleanupFailed) { result.error = played.error; return fail(); }
        if (played.interrupted) continue;
        if (!played.success) { if (result.error.isEmpty()) result.error = played.error; return fail(); }
        if (nextFrame == plan.firstFrame) ++fullPasses;
        if (navigation && navigation->requestedFrame.load() >= 0) continue;
        if (!navigation || !navigation->loop.load()) break;
        // 每轮都复核原件；循环不能永久沿用已被外部修改的来源。
        if (!mix.verifySources(cancelled, &result.error)) return fail();
        nextFrame = plan.firstFrame;
    }
    phaseChanged("verifying");
    if (!mix.verifySources(cancelled, &result.error)) return fail();
    for (const auto& block : pictures) {
        phaseChanged("verifying");
        if (!block->verifySources(cancelled, &result.error)) return fail();
    }
    if (cancelled.load() || !session->matchesContext(project, draft)) return fail();
    result.report = sequencePreviewPlanView(plan, sequence.frameRate);
    result.report.insert("compatibility", compatibility);
    result.report.insert("playbackCompleted", fullPasses > 0); result.report.insert("playedSamples", totalPlayed);
    QVariantList proxies;
    for (const auto& source : session->decoded().sources) if (const auto* proxy = session->videoProxy(source.assetId, source.probe.streamIndex)) {
        const auto& record = proxy->record();
        const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& value) { return value.id == source.assetId; });
        proxies.append(QVariantMap{{"assetId", source.assetId}, {"sourceName", asset == draft.mediaAssets.cend() ? source.assetId : asset->sourceName},
            {"streamIndex", source.probe.streamIndex}, {"proxyId", record.id}, {"sourceSha256", source.probe.sha256}, {"proxySha256", record.proxy.sha256},
            {"description", QStringLiteral("流 %1：原件 %2×%3 → 代理 %4×%5；%6 帧按原帧号一一对应，帧率／位深／色彩／显示比例保持。")
                .arg(source.probe.streamIndex).arg(source.probe.width).arg(source.probe.height).arg(record.proxy.width).arg(record.proxy.height).arg(source.probe.frameCount)}});
    }
    result.report.insert("videoSourceMode", useVideoProxies ? "proxy" : "original");
    result.report.insert("videoProxies", proxies);
    result.report.insert("completedPasses", fullPasses); result.report.insert("seekCount", seeks);
    result.report.insert("publishedVideoFrames", displayed); result.report.insert("skippedVideoFrames", skipped);
    result.report.insert("peak", mix.receipt().peak); result.report.insert("clippedSamples", mix.receipt().clippedSamples);
    result.report.insert("versionId", version); result.report.insert("revisionId", sequence.revisionId);
    result.report.insert("channels", sequence.channels);
    result.report.insert("pictureCache", cacheCounts);
    result.report.insert("duckedClips", plan.multicamGroupId.isEmpty() ? session->plan()->duckedClipIds.size() : 0);
    result.success = true; return result;
}
} // 命名空间 sceneforge::media
