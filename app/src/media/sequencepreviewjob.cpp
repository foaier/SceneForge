#include "sequencepreviewjob.h"
#include "sequencepicturesnapshot.h"
#include "sequencemixsnapshot.h"
#include "../platform/pcmaudiostream.h"
#include <QColorSpace>
#include <QFile>
#include <algorithm>
#include <vector>

namespace sceneforge::media {
SequencePreviewResult playSequencePreview(const project::ProjectInfo& project, const project::ProjectDraft& draft,
    const QString& version, const SequencePreviewPlan& plan, const SequencePreviewWorkers& workers,
    const std::atomic_bool& cancelled, const std::atomic_bool& paused, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged, const QString& cacheRoot)
{
    SequencePreviewResult result;
    const auto fail = [&] { frames->clear(); return result; };
    const auto selected = std::find_if(draft.editSequences.cbegin(), draft.editSequences.cend(), [&](const auto& s) { return s.versionId == version; });
    SequencePreviewPlan checked;
    if (selected == draft.editSequences.cend()
        || !makeSequencePreviewPlan(*selected, plan.firstFrame, plan.endFrame, plan.maximumDimension, &checked, &result.error)
        || checked != plan) {
        result.error = QStringLiteral("预览范围或规格已变化，请重新确认。"); return fail();
    }
    auto session = std::make_shared<SequenceMediaSession>();
    if (!session->prepare(project, draft, version, workers.probe, cancelled, &result.error, {},
        [&](const QString&, int, int) { phaseChanged("preparing"); })) return fail();
    const auto& sequence = session->plan()->sequence;
    SequenceMixSnapshot mix;
    phaseChanged("preparing");
    if (!mix.prepare(workers.mix, session, plan.firstSample, plan.endSample, cancelled, &result.error)) return fail();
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
            &result.error, 180000, maximumSequencePictureBytes, plan.displaySize, cache)) return fail();
        cacheCounts[block->cacheState()] = cacheCounts[block->cacheState()].toInt() + 1;
        pictures.push_back(std::move(block));
    }
    if (!mix.verifySources(cancelled, &result.error) || cancelled.load()) return fail();
    QFile pcm(mix.path());
    if (!pcm.open(QIODevice::ReadOnly) || pcm.size() != mix.receipt().byteCount) {
        result.error = QStringLiteral("序列声音副本缺失或长度变化。"); return fail();
    }
    const FrameTime clock(sequence.frameRate); qint64 lastFrame = -1, displayed = 0, skipped = 0;
    QImage image;
    const auto publish = [&](qint64 played) {
        if (cancelled.load()) return false;
        const auto sample = std::min(plan.endSample - 1, plan.firstSample + played);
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
        frames->publish(image, (plan.firstSample + played) * 10000000 / 48000, false); return true;
    };
    if (!publish(0)) return fail();
    const auto played = platform::streamPcmAudio(mix.format(), plan.endSample - plan.firstSample,
        [&](char* buffer, qint64 count) { return pcm.read(buffer, count); }, cancelled,
        [&] { phaseChanged("playing"); }, publish, &paused, 5);
    result.cleanupFailed = played.cleanupFailed;
    if (!played.success) { if (result.error.isEmpty()) result.error = played.error; return fail(); }
    phaseChanged("verifying");
    if (!mix.verifySources(cancelled, &result.error)) return fail();
    for (const auto& block : pictures) {
        phaseChanged("verifying");
        if (!block->verifySources(cancelled, &result.error)) return fail();
    }
    if (cancelled.load() || !session->matchesContext(project, draft)) return fail();
    result.report = sequencePreviewPlanView(plan, sequence.frameRate);
    result.report.insert("playbackCompleted", true); result.report.insert("playedSamples", played.playedFrames);
    result.report.insert("publishedVideoFrames", displayed); result.report.insert("skippedVideoFrames", skipped);
    result.report.insert("peak", mix.receipt().peak); result.report.insert("clippedSamples", mix.receipt().clippedSamples);
    result.report.insert("versionId", version); result.report.insert("revisionId", sequence.revisionId);
    result.report.insert("pictureCache", cacheCounts);
    result.report.insert("duckedClips", session->plan()->duckedClipIds.size());
    result.success = true; return result;
}
} // 命名空间 sceneforge::media
