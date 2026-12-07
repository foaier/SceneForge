#include "soundmixpreviewjob.h"
#include "soundmixfile.h"
#include "soundmixjob.h"
#include "verifiedmediasnapshot.h"
#include "videopreviewcache.h"
#include "../platform/pcmaudiostream.h"
#include <QFile>
#include <algorithm>

namespace sceneforge::media {
SoundMixPreviewResult playSoundMixPreview(const QString& root, const QVariantMap& plan,
    const project::MediaAssetDraft& asset, qint64 firstFrame, qint64 endFrame,
    const std::atomic_bool& cancelled, PreviewFrameMailbox* frames,
    const std::function<void(const QString&)>& phaseChanged)
{
    SoundMixPreviewResult result;
    const auto failure = [&](const QString& error) { result.error = error; frames->clear(); return result; };
    const auto progress = [&] { phaseChanged("preparing"); };
    progress();
    SoundMixFile mix; VerifiedMediaSnapshot video;
    if (!mix.prepare(root, plan, firstFrame, endFrame, cancelled, progress)) return failure(mix.analysis().error);
    if (!video.prepare(root, asset, 2LL * 1024 * 1024 * 1024, cancelled, &result.error)) return failure(result.error);
    // 先核对原始帧扫描属性，避免系统色彩转换隐式去隔行后掩盖原片限制。
    progress();
    const auto originalTiming = platform::readNativeVideoTiming(video.path(), cancelled);
    if (!originalTiming.success) return failure(originalTiming.error);
    if (originalTiming.interlacedFrames || originalTiming.unknownScanFrames)
        return failure(QStringLiteral("原视频含隔行帧或帧扫描属性不明确，当前混音画面预览无法可靠显示。"));
    const auto firstTicks = firstFrame * 10000000 / pcmMixSampleRate;
    const auto endTicks = endFrame * 10000000 / pcmMixSampleRate;
    VideoPreviewCache picture;
    if (!picture.prepare(video.path(), firstTicks, endTicks, cancelled, &result.error, progress)) return failure(result.error);
    if (picture.frameCount() == 0) return failure(QStringLiteral("所选混音区间没有对应画面，请缩小区间或重新选择视频。"));
    if (picture.timing().firstTicks != originalTiming.firstTicks || picture.timing().endTicks != originalTiming.endTicks)
        return failure(QStringLiteral("画面预览解码时序与原视频检查不一致，未开始播放。"));
    progress();
    if (!mix.verifySources(cancelled, &result.error, progress) || !video.verifyOriginal(cancelled, &result.error)) return failure(result.error);
    QFile pcm(mix.path()); const auto analysis = mix.analysis();
    if (!pcm.open(QIODevice::ReadOnly) || pcm.size() != analysis.format.dataBytes)
        return failure(QStringLiteral("混音副本缺失或长度变化，未开始共同预览。"));
    const auto publish = [&](qint64 played) {
        if (cancelled.load()) return false;
        const auto ticks = (firstFrame + played) * 10000000 / pcmMixSampleRate;
        bool gap = false; QString error;
        const auto image = picture.frameAt(std::min(ticks, endTicks - 1), &gap, &error);
        if (!error.isEmpty()) { result.error = error; return false; }
        frames->publish(image, ticks, gap); return true;
    };
    if (!publish(0)) return failure(result.error);
    const auto played = platform::streamPcmAudio(analysis.format, analysis.format.frameCount,
        [&](char* bytes, qint64 count) { return pcm.read(bytes, count); }, cancelled,
        [&] { phaseChanged("playing"); }, publish);
    result.cleanupFailed = played.cleanupFailed;
    if (!played.success) return failure(result.error.isEmpty() ? played.error : result.error);
    const auto verifying = [&] { phaseChanged("verifying"); }; verifying();
    if (!mix.verifySources(cancelled, &result.error, verifying) || !video.verifyOriginal(cancelled, &result.error)
        || cancelled.load()) return failure(result.error);
    result.report = soundMixReport(analysis, firstFrame);
    result.report.insert("playbackCompleted", true);
    result.report.insert("videoDurationSeconds", (originalTiming.endTicks - originalTiming.firstTicks) / 10000000.0);
    result.report.insert("videoDiscontinuities", originalTiming.gapCount);
    result.report.insert("extendsBeyondVideo", endTicks > originalTiming.endTicks - originalTiming.firstTicks);
    result.report.insert("previewFrames", picture.frameCount());
    result.report.insert("playedFrames", played.playedFrames);
    result.success = true; return result;
}
}
