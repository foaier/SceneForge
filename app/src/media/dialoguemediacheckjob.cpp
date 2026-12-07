#include "dialoguemediacheckjob.h"
#include "audiodecodesnapshot.h"
#include "subtitlecues.h"
#include "verifiedmediasnapshot.h"
#include "../platform/nativevideotiming.h"
#include <QDateTime>
#include <QFile>

namespace sceneforge::media {
DialogueMediaCheckResult checkDialogueMedia(const DialogueMediaCheckInput& input, const std::atomic_bool& cancelled)
{
    DialogueMediaCheckResult result;
    AudioDecodeSnapshot audio;
    if (!audio.prepare(input.root, input.audioAsset, cancelled, &result.error)) return result;
    const auto actual = audio.format(); const auto expected = input.audio.format;
    if (actual != expected
        || input.audio.firstFrame < 0 || input.audio.endFrame > actual.frameCount || input.audio.endFrame <= input.audio.firstFrame) {
        result.error = QStringLiteral("录音实测格式或片段与候选记录不一致，请重新核对原件。"); return result;
    }
    VerifiedMediaSnapshot video;
    if (!video.prepare(input.root, input.video, 2LL * 1024 * 1024 * 1024, cancelled, &result.error)) return result;
    const auto timing = platform::readNativeVideoTiming(video.path(), cancelled);
    if (!timing.success) { result.error = timing.error; return result; }
    const qint64 audioStart = input.audio.placementMilliseconds * 10000;
    const qint64 audioDuration = ((input.audio.endFrame - input.audio.firstFrame) * 10000000 + actual.sampleRate - 1) / actual.sampleRate;
    const qint64 audioEnd = audioStart + audioDuration;
    const qint64 pictureDuration = timing.endTicks - timing.firstTicks;
    QVariantList findings;
    const auto add = [&](const QString& rule, const QString& message) { findings.append(QVariantMap{{"rule", rule}, {"message", message}}); };
    if (audioEnd > pictureDuration) add("outside_video", QStringLiteral("录音片段超出所选视频的解码画面范围。"));
    if (timing.gapCount) add("video_gaps", QStringLiteral("视频流时间戳存在间隙或重叠；范围内不代表每个时刻都有连续画面。"));
    QVariantList cues;
    VerifiedMediaSnapshot subtitle;
    if (!input.subtitle.id.isEmpty()) {
        if (!subtitle.prepare(input.root, input.subtitle, 4LL * 1024 * 1024, cancelled, &result.error)) return result;
        QFile file(subtitle.path());
        if (!file.open(QIODevice::ReadOnly)) { result.error = QStringLiteral("字幕副本无法读取。"); return result; }
        const auto subtitleBytes = file.readAll();
        if (subtitleBytes.size() != input.subtitle.fileSize || file.error() != QFileDevice::NoError) {
            result.error = QStringLiteral("字幕副本读取不完整，未采用部分字幕内容。"); return result;
        }
        const auto parsed = readSubtitleCues(subtitleBytes, input.subtitle.format, cancelled);
        if (!parsed.success) { result.error = parsed.error; return result; }
        for (const auto& cue : parsed.cues) cues.append(QVariantMap{{"index", cue.index}, {"identifier", cue.identifier},
            {"startMilliseconds", cue.startMilliseconds}, {"endMilliseconds", cue.endMilliseconds}, {"text", cue.text},
            {"label", QStringLiteral("%1 · %2–%3 秒 · %4").arg(cue.index).arg(cue.startMilliseconds / 1000.0).arg(cue.endMilliseconds / 1000.0).arg(cue.text.simplified().left(60))}});
    }
    // 所有读取完成后再次核验原件；任何一个变化都不能返回“检查成功”的旧范围。
    if (!audio.verifySource(cancelled, &result.error) || !video.verifyOriginal(cancelled, &result.error)
        || (!input.subtitle.id.isEmpty() && !subtitle.verifyOriginal(cancelled, &result.error)) || cancelled.load()) return result;
    result.report = {{"checkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, {"text", input.text}, {"language", input.language},
        {"audioStartTicks", audioStart}, {"audioEndTicks", audioEnd}, {"videoDurationTicks", pictureDuration},
        {"videoStartTicks", timing.firstTicks}, {"frameCount", timing.frameCount}, {"width", timing.width}, {"height", timing.height},
        {"interlacedFrames", timing.interlacedFrames}, {"unknownScanFrames", timing.unknownScanFrames},
        {"videoAssetId", input.video.id}, {"videoName", input.video.sourceName}, {"videoSha256", input.video.sha256},
        {"subtitleAssetId", input.subtitle.id}, {"subtitleName", input.subtitle.sourceName}, {"subtitleSha256", input.subtitle.sha256},
        {"audioCandidateId", input.audio.id}, {"cues", cues}, {"findings", findings}};
    result.success = true; return result;
}
QVariantMap compareDialogueSubtitle(const QVariantMap& report, int cueIndex)
{
    QVariantMap cue;
    for (const auto& value : report.value("cues").toList()) if (value.toMap().value("index").toInt() == cueIndex) cue = value.toMap();
    if (cue.isEmpty() || report.value("subtitleAssetId").toString().isEmpty()) return {};
    QVariantList peers;
    for (const auto& value : report.value("cues").toList())
        if (value.toMap().value("index").toInt() != cueIndex) peers.append(value);
    return compareSubtitleTiming(report, cue, peers);
}
QVariantMap compareSubtitleTiming(const QVariantMap& report, const QVariantMap& cue, const QVariantList& peers)
{
    if (cue.isEmpty()) return {};
    const auto start = cue.value("startMilliseconds").toLongLong() * 10000;
    const auto end = cue.value("endMilliseconds").toLongLong() * 10000;
    const auto audioStart = report.value("audioStartTicks").toLongLong();
    const auto audioEnd = report.value("audioEndTicks").toLongLong();
    QVariantList findings;
    const auto add = [&](const QString& rule, const QString& message) { findings.append(QVariantMap{{"rule", rule}, {"message", message}}); };
    const auto normalize = [](const QString& value) { return value.normalized(QString::NormalizationForm_C).simplified(); };
    if (normalize(cue.value("text").toString()) != normalize(report.value("text").toString()))
        add("subtitle_text", QStringLiteral("所选字幕文字与当前台词不同，请核对译文或断句；此检查不识别录音中实际说出的内容。"));
    if (start >= audioEnd || end <= audioStart) add("subtitle_no_overlap", QStringLiteral("字幕与录音片段的时间范围没有交集。"));
    else if (start > audioStart || end < audioEnd) add("subtitle_coverage", QStringLiteral("所选字幕未覆盖完整录音片段，可能需要调整分句或时间。"));
    if (end > report.value("videoDurationTicks").toLongLong()) add("subtitle_outside_video", QStringLiteral("所选字幕超出解码画面范围。"));
    for (const auto& other : peers) {
        const auto value = other.toMap();
        // 批次共享整轨列表，按稳定段身份排除自身，避免为每一段复制其余上万段。
        if (!cue.value("id").toString().isEmpty() && value.value("id") == cue.value("id")) continue;
        if (value.value("startMilliseconds").toLongLong() * 10000 < end
            && value.value("endMilliseconds").toLongLong() * 10000 > start) {
            add("subtitle_overlap", QStringLiteral("所选字幕与其他字幕段重叠，可能是多角色同时发言，请人工复核。")); break;
        }
    }
    return {{"cue", cue}, {"findings", findings}, {"startOffsetMilliseconds", (start - audioStart) / 10000.0},
        {"endOffsetMilliseconds", (end - audioEnd) / 10000.0}};
}
} // 命名空间 sceneforge::media
