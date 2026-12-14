#include "sequencepreviewjob.h"
#include "sequencepicturesnapshot.h"
#include "sequencemixsnapshot.h"
#include "sequencecompatibility.h"
#include "sequenceframeanalysis.h"
#include "pcmsignalanalysis.h"
#include "sequencedialogueanalysis.h"
#include "../platform/pcmaudiostream.h"
#include <QColorSpace>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <algorithm>
#include <vector>

namespace sceneforge::media {
namespace {
QString stableFindingId(const QString& projectId, const QString& versionId, const QString& revisionId,
                        const QString& kind, const QVariantMap& finding)
{
    const QJsonObject identity{{QStringLiteral("projectId"), projectId},
        {QStringLiteral("versionId"), versionId}, {QStringLiteral("revisionId"), revisionId},
        {QStringLiteral("kind"), kind}, {QStringLiteral("finding"), QJsonObject::fromVariantMap(finding)}};
    return QString::fromLatin1(QCryptographicHash::hash(QJsonDocument(identity).toJson(QJsonDocument::Compact),
        QCryptographicHash::Sha256).toHex());
}

QVariantList videoEditTargets(const project::EditSequenceDraft& sequence, qint64 firstFrame, qint64 endFrame)
{
    QVariantList targets;
    QVariantMap previous, next; qint64 previousDistance = std::numeric_limits<qint64>::max(), nextDistance = std::numeric_limits<qint64>::max();
    for (const auto& track : sequence.videoTracks) if (track.visible) for (const auto& clip : track.clips) {
        const auto clipEnd = clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate);
        const QVariantMap target{{"trackId", track.id}, {"trackName", track.name}, {"clipId", clip.id}, {"mediaType", "video"}};
        if (firstFrame < clipEnd && endFrame > clip.startFrame) targets.append(target);
        else if (clipEnd <= firstFrame && firstFrame - clipEnd < previousDistance) { previous = target; previousDistance = firstFrame - clipEnd; }
        else if (clip.startFrame >= endFrame && clip.startFrame - endFrame < nextDistance) { next = target; nextDistance = clip.startFrame - endFrame; }
    }
    // A black gap has no intersecting clip. Offer the nearest clip on each side as edit destinations.
    if (targets.isEmpty()) { if (!previous.isEmpty()) targets.append(previous); if (!next.isEmpty()) targets.append(next); }
    return targets;
}
QVariantList audioEditTargets(const project::EditSequenceDraft& sequence, qint64 firstSample, qint64 endSample)
{
    QVariantList targets;
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips) {
        const auto clipEnd = clip.startSample + project::sequenceAudioSampleCount(clip);
        if (firstSample < clipEnd && endSample > clip.startSample)
            targets.append(QVariantMap{{"trackId", track.id}, {"trackName", track.name}, {"clipId", clip.id}, {"mediaType", "audio"}});
    }
    return targets;
}
QVariantList contextEditTargets(const project::EditSequenceDraft& sequence, const project::ProjectDraft& draft,
    const QVariantMap& finding)
{
    QVariantList targets;
    const auto addSubtitle = [&](const QString& bindingId) {
        if (bindingId.isEmpty()) return;
        const auto binding = std::find_if(sequence.subtitleBindings.cbegin(), sequence.subtitleBindings.cend(),
            [&](const auto& value) { return value.id == bindingId; });
        if (binding == sequence.subtitleBindings.cend()) return;
        QString language = sequence.language;
        for (const auto& track : draft.subtitleTracks) if (track.id == binding->trackId) { language = track.language; break; }
        targets.append(QVariantMap{{"trackId", bindingId}, {"trackName", QStringLiteral("字幕样式 · %1").arg(language)},
            {"clipId", bindingId}, {"mediaType", "subtitle"}});
    };
    const auto rule = finding.value("rule").toString();
    if (rule == "subtitle_overlap_risk") {
        for (const auto& value : finding.value("subtitleBindings").toList()) addSubtitle(value.toString());
    } else if (rule == "subtitle_graphic_overlap_risk") {
        addSubtitle(finding.value("subtitleBinding").toString());
        const auto trackId = std::find_if(sequence.graphicTracks.cbegin(), sequence.graphicTracks.cend(), [&](const auto& track) {
            return std::any_of(track.clips.cbegin(), track.clips.cend(), [&](const auto& clip) { return clip.id == finding.value("graphicClip").toString(); });
        });
        if (trackId != sequence.graphicTracks.cend()) targets.append(QVariantMap{{"trackId", trackId->id},
            {"trackName", trackId->name}, {"clipId", finding.value("graphicClip")}, {"mediaType", "graphic"}});
    }
    return targets;
}
}
SequencePreviewResult playSequencePreview(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& version, const SequencePreviewPlan& plan, const SequencePreviewWorkers& workers,
    const std::atomic_bool& cancelled, const std::atomic_bool& paused, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged, const QString& cacheRoot, SequencePreviewNavigation* navigation, const QString& compatibilityConsent,
    bool useVideoProxies, bool bypassAudioEffects)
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
        180000, maximumSequencePreviewBytes, plan.multicamGroupId, bypassAudioEffects)) return fail();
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
    auto frameAnalysis = analyzeSequencePreviewFrames(plan.firstFrame, plan.endFrame, plan.displaySize,
        [&](qint64 position, QByteArray* rgba64, QString* error) {
            if (position < plan.firstFrame || position >= plan.endFrame || !rgba64) {
                if (error) *error = QStringLiteral("画面检查请求超出已准备的预览区间。");
                return false;
            }
            const auto index = (position - plan.firstFrame) / blockFrames;
            SequenceVideoFrame frame;
            if (!pictures[size_t(index)]->readFrame(position, cancelled, &frame, error)) return false;
            if (frame.width != plan.displaySize.width() || frame.height != plan.displaySize.height()) {
                if (error) *error = QStringLiteral("已准备的画面尺寸与序列预览计划不一致。");
                return false;
            }
            *rgba64 = std::move(frame.rgba64); return true;
        }, cancelled);
    if (!frameAnalysis.success) { result.error = frameAnalysis.error; return fail(); }
    if (!mix.verifySources(cancelled, &result.error) || cancelled.load()) return fail();
    QFile pcm(mix.path());
    if (!pcm.open(QIODevice::ReadOnly) || pcm.size() != mix.receipt().byteCount) {
        result.error = QStringLiteral("序列声音副本缺失或长度变化。"); return fail();
    }
    auto signalReport = analyzeRawPcmSignal(mix.path(), mix.format(), cancelled);
    if (!signalReport.success) { result.error = signalReport.error; return fail(); }
    auto signalFindings = signalReport.report.value("findings").toList();
    const auto measurements = signalReport.report.value("channels").toList();
    const FrameTime clock(sequence.frameRate);
    for (auto& entry : signalFindings) {
        auto finding = entry.toMap();
        const auto channel = finding.value("channel").toInt();
        const auto measurement = channel >= 0 && channel < measurements.size() ? measurements[channel].toMap() : QVariantMap{};
        qint64 offset = 0;
        if (finding.value("rule") == "over_full_scale") offset = measurement.value("firstOverScaleFrame").toLongLong();
        else if (finding.value("rule") == "full_scale") offset = measurement.value("firstFullScaleFrame").toLongLong();
        else if (finding.value("rule") == "quiet_interval") offset = measurement.value("longestQuietStartFrame").toLongLong();
        const auto sequenceSample = plan.firstSample + std::max<qint64>(0, offset);
        finding.insert("sequenceSample", sequenceSample);
        finding.insert("sequenceFrame", clock.frameAtSample(sequenceSample, 48000));
        qint64 findingFirstSample = plan.firstSample, findingEndSample = plan.endSample;
        if (finding.value("rule") == "over_full_scale" || finding.value("rule") == "full_scale") {
            findingFirstSample = sequenceSample; findingEndSample = std::min(plan.endSample, sequenceSample + 1);
        } else if (finding.value("rule") == "quiet_interval") {
            findingFirstSample = sequenceSample;
            findingEndSample = std::min(plan.endSample, sequenceSample + measurement.value("longestQuietFrames").toLongLong());
        }
        const auto findingFirstFrame = clock.frameAtSample(findingFirstSample, 48000);
        const auto findingEndFrame = std::max(findingFirstFrame + 1,
            clock.frameAtSample(std::max(findingFirstSample, findingEndSample - 1), 48000) + 1);
        finding.insert("category", QStringLiteral("audio"));
        finding.insert("firstFrame", findingFirstFrame);
        finding.insert("endFrame", findingEndFrame);
        finding.insert("editTargets", audioEditTargets(sequence, findingFirstSample, findingEndSample));
        finding.insert("id", stableFindingId(project.id, version, sequence.revisionId, QStringLiteral("audio"), finding));
        entry = finding;
    }
    signalReport.report.insert("findings", signalFindings);
    signalReport.report.insert("sequenceFirstSample", plan.firstSample);
    signalReport.report.insert("sequenceEndSample", plan.endSample);
    signalReport.report.insert("coordinateBasis", QStringLiteral("所选剪辑序列的采样与帧坐标；静音、低电平和峰值线索仅供试听复核。"));
    if (plan.multicamGroupId.isEmpty()) {
        SequenceRenderSnapshot snapshot;
        if (!makeSequenceRenderSnapshot(*session, &snapshot, &result.error)) return fail();
        const auto balance = analyzeSequenceDialogueBalance(snapshot, plan.firstSample, plan.endSample, cancelled);
        if (!balance.success) { result.error = balance.error; return fail(); }
        for (const auto& entry : balance.report.value("findings").toList()) {
            auto finding = entry.toMap();
            const auto first = finding.value("firstSample").toLongLong(), end = finding.value("endSample").toLongLong();
            finding.insert("category", QStringLiteral("audio"));
            finding.insert("sequenceSample", first); finding.insert("sequenceFrame", clock.frameAtSample(first, 48000));
            finding.insert("firstFrame", clock.frameAtSample(first, 48000));
            finding.insert("endFrame", clock.frameAtSample(end - 1, 48000) + 1);
            finding.insert("editTargets", audioEditTargets(sequence, first, end));
            finding.insert("id", stableFindingId(project.id, version, sequence.revisionId, QStringLiteral("audio"), finding));
            signalFindings.append(finding);
        }
        signalReport.report.insert("dialogueBalanceMethod", balance.report.value("method"));
        signalReport.report.insert("dialogueBalanceTruncated", balance.report.value("truncated"));
    }
    qint64 lastFrame = -1, displayed = 0, skipped = 0;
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
    result.report.insert("audioSignalAnalysis", signalReport.report);
    auto videoReport = frameAnalysis.report;
    auto videoFindings = videoReport.value("findings").toList();
    const auto contextAnalysis = analyzeSequencePreviewContext(sequence, session->decoded().sources,
        session->plan()->subtitles, plan.firstFrame, plan.endFrame);
    bool contextTruncated = contextAnalysis.value("truncated").toBool();
    for (const auto& entry : contextAnalysis.value("findings").toList()) {
        if (videoFindings.size() >= 100) { contextTruncated = true; break; }
        auto finding = entry.toMap();
        QVariantList targets;
        const auto rule = finding.value("rule").toString();
        if (rule == QStringLiteral("sync_reference_drift")) {
            targets.append(QVariantMap{{"trackId", finding.value("trackId")}, {"trackName", finding.value("trackName")},
                {"clipId", finding.value("clipId")}, {"mediaType", finding.value("mediaType")}});
            if (finding.value("mediaType") == QStringLiteral("audio")) {
                finding.insert("editTargets", targets);
                finding.insert("category", QStringLiteral("audio"));
                finding.insert("id", stableFindingId(project.id, version, sequence.revisionId, QStringLiteral("audio"), finding));
                if (signalFindings.size() >= 100) { contextTruncated = true; continue; }
                signalFindings.append(finding);
                continue;
            }
        } else if (rule.startsWith("subtitle_")) targets = contextEditTargets(sequence, draft, finding);
        else targets = videoEditTargets(sequence, finding.value("firstFrame").toLongLong(), finding.value("endFrame").toLongLong());
        finding.insert("editTargets", targets);
        videoFindings.append(finding);
    }
    for (auto& entry : videoFindings) {
        auto finding = entry.toMap();
        if (finding.value("editTargets").toList().isEmpty())
            finding.insert("editTargets", videoEditTargets(sequence, finding.value("firstFrame").toLongLong(), finding.value("endFrame").toLongLong()));
        finding.insert("category", QStringLiteral("video"));
        finding.insert("id", stableFindingId(project.id, version, sequence.revisionId, QStringLiteral("video"), finding));
        entry = finding;
    }
    videoReport.insert("findings", videoFindings);
    videoReport.insert("contextFindingsTruncated", contextTruncated);
    videoReport.insert("layoutComparisons", contextAnalysis.value("layoutComparisons"));
    videoReport.insert("contextMethod", contextAnalysis.value("method"));
    videoReport.insert("aspectRelativeThreshold", contextAnalysis.value("aspectRelativeThreshold"));
    signalReport.report.insert("findings", signalFindings);
    result.report.insert("audioSignalAnalysis", signalReport.report);
    result.report.insert("videoFrameAnalysis", videoReport);
    result.report.insert("versionId", version); result.report.insert("revisionId", sequence.revisionId);
    result.report.insert("channels", sequence.channels);
    result.report.insert("audioEffectsBypassed", bypassAudioEffects);
    result.report.insert("pictureCache", cacheCounts);
    result.report.insert("duckedClips", plan.multicamGroupId.isEmpty() ? session->plan()->duckedClipIds.size() : 0);
    result.success = true; return result;
}
} // 命名空间 sceneforge::media
