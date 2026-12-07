#include "soundmixsubtitles.h"
#include <QSet>

namespace sceneforge::media {
namespace {
bool intersects(qint64 first, qint64 last, qint64 otherFirst, qint64 otherLast)
{ return first < otherLast && otherFirst < last; }
}
QVariantMap soundMixSubtitleSelection(const QVariantMap& baseline, const QString& trackId,
                                     qint64 firstFrame, qint64 endFrame)
{
    QVariantMap result{{"ready", true}, {"selected", !trackId.isEmpty()}, {"firstFrame", firstFrame}, {"endFrame", endFrame}};
    if (trackId.isEmpty()) return result;
    QVariantMap track;
    for (const auto& value : baseline.value("subtitleTracks").toList())
        if (value.toMap().value("id") == trackId) track = value.toMap();
    const auto plan = baseline.value("plan").toMap();
    if (track.isEmpty() || track.value("shotId").toString().isEmpty() || track.value("shotId") != plan.value("shotId")
        || track.value("language").toString().compare(plan.value("language").toString(), Qt::CaseInsensitive) != 0
        || track.value("positionUnresolved").toBool())
        return {{"ready", false}, {"error", QStringLiteral("请选择同语言、同镜头且时间零点已明确的字幕轨。")}};

    QVariantList cues, issues;
    QSet<QString> subtitledCandidates;
    int outside = 0, clipped = 0;
    for (const auto& value : track.value("segments").toList()) {
        const auto segment = value.toMap();
        // 毫秒字幕先换算到混音采样坐标，保持选区起止与半开区间一致。
        const auto first = segment.value("startMilliseconds").toLongLong() * 48;
        const auto last = segment.value("endMilliseconds").toLongLong() * 48;
        if (!intersects(first, last, firstFrame, endFrame)) { ++outside; continue; }
        if (first < firstFrame || last > endFrame) ++clipped;
        QVariantMap source;
        for (const auto& entry : plan.value("sources").toList()) {
            const auto item = entry.toMap();
            if (item.value("dialogue").toBool() && item.value("clip").toMap().value("id") == segment.value("candidateId")) source = item;
        }
        const auto input = segment.value("currentSource").toMap();
        const bool included = !source.isEmpty() && !input.isEmpty()
            && source.value("asset").toMap().value("id") == input.value("audioAssetId")
            && source.value("asset").toMap().value("sha256") == input.value("audioSha256");
        bool heardInRange = false;
        if (included) {
            const auto clip = source.value("clip").toMap();
            const auto rate = clip.value("format").toMap().value("sampleRate").toLongLong();
            const auto frames = clip.value("endFrame").toLongLong() - clip.value("firstFrame").toLongLong();
            const auto start = source.value("startMilliseconds").toLongLong() * 48;
            heardInRange = rate > 0 && intersects(start, start + (frames * 48000 + rate - 1) / rate, firstFrame, endFrame);
            subtitledCandidates.insert(segment.value("candidateId").toString());
        }
        QStringList warnings;
        if (segment.value("status") != "reviewed") warnings.append(segment.value("message").toString());
        if (!segment.value("differences").toString().isEmpty()) warnings.append(segment.value("differences").toString());
        if (!included) warnings.append(QStringLiteral("对应录音未混入本次预览，可能已静音、替换或失去关联；字幕仅供对照"));
        else if (!heardInRange) warnings.append(QStringLiteral("对应录音不在所选播放区间内；字幕仅供对照"));
        const auto detail = warnings.join(QStringLiteral("；"));
        if (!detail.isEmpty()) issues.append(QVariantMap{{"segmentId", segment.value("id")},
            {"title", segment.value("speaker").toString() + QStringLiteral("：") + segment.value("text").toString().left(40)}, {"detail", detail}});
        cues.append(QVariantMap{{"id", segment.value("id")}, {"revisionId", segment.value("revisionId")},
            {"dialogueId", segment.value("dialogueId")}, {"candidateId", segment.value("candidateId")},
            {"text", segment.value("text")}, {"speaker", segment.value("speaker")},
            {"startMilliseconds", segment.value("startMilliseconds")}, {"endMilliseconds", segment.value("endMilliseconds")},
            {"audioIncluded", included}, {"audioInRange", heardInRange}, {"warning", detail}});
    }
    int missing = 0;
    for (const auto& value : plan.value("sources").toList()) {
        const auto source = value.toMap(), clip = source.value("clip").toMap();
        if (!source.value("dialogue").toBool() || subtitledCandidates.contains(clip.value("id").toString())) continue;
        const auto start = source.value("startMilliseconds").toLongLong() * 48;
        const auto rate = clip.value("format").toMap().value("sampleRate").toLongLong();
        const auto frames = clip.value("endFrame").toLongLong() - clip.value("firstFrame").toLongLong();
        if (rate > 0 && intersects(start, start + (frames * 48000 + rate - 1) / rate, firstFrame, endFrame)) {
            ++missing;
            issues.append(QVariantMap{{"title", source.value("title")}, {"detail", QStringLiteral("选区内这条对白没有对应字幕；未自动补写。")}});
        }
    }
    result.insert("trackId", trackId); result.insert("trackRevisionId", track.value("revisionId"));
    result.insert("language", track.value("language")); result.insert("shotId", track.value("shotId"));
    result.insert("segments", cues); result.insert("issues", issues); result.insert("outsideSegments", outside);
    result.insert("clippedSegments", clipped); result.insert("missingDialogueSubtitles", missing);
    return result;
}
QVariantList activeSoundMixSubtitles(const QVariantMap& selection, qint64 positionTicks)
{
    QVariantList active;
    // 与设备发布位置采用同一整数换算；选区可从非整毫秒的采样帧开始。
    if (!selection.value("ready").toBool() || !selection.value("selected").toBool()
        || positionTicks < selection.value("firstFrame").toLongLong() * 10000000 / 48000
        || positionTicks >= selection.value("endFrame").toLongLong() * 10000000 / 48000) return active;
    for (const auto& value : selection.value("segments").toList()) {
        const auto cue = value.toMap();
        if (positionTicks >= cue.value("startMilliseconds").toLongLong() * 10000
            && positionTicks < cue.value("endMilliseconds").toLongLong() * 10000) active.append(cue);
    }
    return active;
}
}
