#include "dialoguepreviewjob.h"
#include "audiodecodesnapshot.h"
#include "verifiedmediasnapshot.h"
#include "videopreviewcache.h"
#include "../platform/pcmaudiostream.h"
#include <QFile>
#include <QJsonObject>
#include <algorithm>

namespace sceneforge::media {
DialoguePreviewResult playDialoguePreview(const DialogueMediaCheckInput& input, const QVariantMap& cue,
    const std::atomic_bool& cancelled, PreviewFrameMailbox* frames, const std::function<void(const QString&)>& phaseChanged,
    const QVariantMap& formalSubtitle)
{
    DialoguePreviewResult result;
    const auto failure = [&](const QString& error) {
        result.cancelled = cancelled.load(); result.error = error; frames->clear(); return result;
    };
    phaseChanged("preparing");
    const auto checked = checkDialogueMedia(input, cancelled);
    if (!checked.success) return failure(checked.error);
    if (checked.report.value("interlacedFrames").toInt() || checked.report.value("unknownScanFrames").toInt())
        return failure(QStringLiteral("原视频含隔行帧或帧扫描属性不明确，当前共同预览无法可靠显示。"));
    QVariantMap comparison;
    if (!formalSubtitle.isEmpty()) {
        if (!input.subtitle.id.isEmpty()) return failure(QStringLiteral("一次预览只能明确选择一种字幕来源。"));
        comparison = compareSubtitleTiming(checked.report, formalSubtitle.value("cue").toMap(), formalSubtitle.value("peers").toList());
    }
    if (!input.subtitle.id.isEmpty()) {
        comparison = compareDialogueSubtitle(checked.report, cue.value("index").toInt());
        auto actual = comparison.value("cue").toMap(); actual.remove("label");
        if (actual.isEmpty() || QJsonObject::fromVariantMap(actual) != QJsonObject::fromVariantMap(cue))
            return failure(QStringLiteral("字幕段与保存的关联不同，请先重新检查并确认。"));
    }
    // 保留独立媒体副本直至设备停止；检查后原件变化不能混入本次播放。
    phaseChanged("preparing");
    AudioDecodeSnapshot audio; VerifiedMediaSnapshot video, subtitle;
    if (!audio.prepare(input.root, input.audioAsset, cancelled, &result.error)
        || !video.prepare(input.root, input.video, 2LL * 1024 * 1024 * 1024, cancelled, &result.error)
        || (!input.subtitle.id.isEmpty() && !subtitle.prepare(input.root, input.subtitle, 4LL * 1024 * 1024, cancelled, &result.error))) return failure(result.error);
    const auto format = audio.format();
    if (format != input.audio.format) return failure(QStringLiteral("录音解码参数与候选不同，未开始共同预览。"));
    const auto firstTicks = checked.report.value("audioStartTicks").toLongLong(), endTicks = checked.report.value("audioEndTicks").toLongLong();
    VideoPreviewCache picture;
    if (!picture.prepare(video.path(), firstTicks, endTicks, cancelled, &result.error, [&] { phaseChanged("preparing"); })) return failure(result.error);
    if (picture.frameCount() == 0) return failure(QStringLiteral("所选录音片段没有对应的可显示画面，请调整画面位置或片段。"));
    if (picture.timing().firstTicks != checked.report.value("videoStartTicks").toLongLong()
        || picture.timing().endTicks - picture.timing().firstTicks != checked.report.value("videoDurationTicks").toLongLong())
        return failure(QStringLiteral("画面预览解码时序与检查不一致，未开始播放。"));
    phaseChanged("preparing");
    if (!audio.verifySource(cancelled, &result.error) || !video.verifyOriginal(cancelled, &result.error)
        || (!input.subtitle.id.isEmpty() && !subtitle.verifyOriginal(cancelled, &result.error))) return failure(result.error);
    QFile pcm(audio.pcmPath());
    if (!pcm.open(QIODevice::ReadOnly) || !pcm.seek(format.dataOffset + input.audio.firstFrame * format.frameBytes))
        return failure(QStringLiteral("无法读取所选录音片段。"));
    const auto totalFrames = input.audio.endFrame - input.audio.firstFrame;
    const auto publish = [&](qint64 played) {
        if (cancelled.load()) return false;
        const auto ticks = firstTicks + played * 10000000 / format.sampleRate;
        bool gap = false; QString error;
        const auto image = picture.frameAt(std::min(ticks, endTicks - 1), &gap, &error);
        if (!error.isEmpty()) { result.error = error; return false; }
        frames->publish(image, ticks, gap); return true;
    };
    if (!publish(0)) return failure(result.error);
    const auto played = platform::streamPcmAudio(format, totalFrames,
        [&](char* bytes, qint64 count) { return pcm.read(bytes, count); }, cancelled,
        [&] { phaseChanged("playing"); }, publish);
    if (!played.success) return failure(result.error.isEmpty() ? played.error : result.error);
    phaseChanged("verifying");
    if (!audio.verifySource(cancelled, &result.error) || !video.verifyOriginal(cancelled, &result.error)
        || (!input.subtitle.id.isEmpty() && !subtitle.verifyOriginal(cancelled, &result.error)) || cancelled.load()) return failure(result.error);
    result.report = checked.report; result.report.remove("cues"); result.report.insert("comparison", comparison);
    result.report.insert("previewFrames", picture.frameCount()); result.report.insert("playedFrames", played.playedFrames);
    result.report.insert("playbackWarning", played.warning);
    if (!formalSubtitle.isEmpty()) {
        // 记录实际使用的轨、段及修订；不把本次播放写成持久确认或文件字幕关联。
        auto selected = formalSubtitle; selected.remove("peers");
        result.report.insert("formalSubtitle", selected);
    }
    result.success = true; return result;
}
}
