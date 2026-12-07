#include "dialoguemedialink.h"
#include "projectdraft.h"
#include <QDateTime>
#include <QJsonObject>
#include <QRegularExpression>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool text(const QVariantMap& map, const QString& key, int limit, bool required = true)
{
    const auto value = map.value(key);
    return value.metaType().id() == QMetaType::QString && value.toString().size() <= limit
        && (!required || !value.toString().trimmed().isEmpty());
}
bool id(const QVariantMap& map, const QString& key, bool required = true)
{ return text(map, key, 80, required) && ((!required && map.value(key).toString().isEmpty()) || !QUuid::fromString(map.value(key).toString()).isNull()); }
bool hash(const QVariantMap& map, const QString& key)
{
    static const QRegularExpression pattern(QStringLiteral("^[0-9a-f]{64}$"));
    return text(map, key, 64) && pattern.match(map.value(key).toString()).hasMatch();
}
bool same(const QVariantMap& a, const QVariantMap& b) { return QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
}
QVariantMap dialogueMediaLinkInput(const ProjectDraft& draft, const DialogueLineDraft& line, const DialogueAudioDraft& audio)
{
    QString digest;
    for (const auto& asset : draft.mediaAssets) if (asset.id == audio.assetId) digest = asset.sha256;
    return {{"candidateId", audio.id}, {"audioAssetId", audio.assetId}, {"audioSha256", digest}, {"shotId", audio.shotId},
        {"text", line.text}, {"language", line.language}, {"characterId", line.characterId}, {"speakerKind", line.speakerKind},
        {"firstFrame", audio.firstFrame}, {"endFrame", audio.endFrame}, {"sampleRate", audio.format.sampleRate},
        {"placementMilliseconds", audio.placementMilliseconds}};
}
bool validateDialogueMediaLink(const QVariantMap& link, QString* error)
{
    if (link.isEmpty()) return true;
    const auto fail = [&] { if (error) *error = QStringLiteral("对白媒体关联的身份、字幕段或确认快照损坏，原记录已保留。"); return false; };
    if (link.size() != 9 || link.value("input").metaType().id() != QMetaType::QVariantMap
        || link.value("cue").metaType().id() != QMetaType::QVariantMap || link.value("reviewRequired").metaType().id() != QMetaType::Bool
        || !id(link, "videoAssetId") || !hash(link, "videoSha256") || !id(link, "subtitleAssetId", false)
        || !text(link, "subtitleSha256", 64, false) || !text(link, "checkedAt", 80) || !text(link, "confirmedAt", 80)) return fail();
    const auto checked = QDateTime::fromString(link.value("checkedAt").toString(), Qt::ISODateWithMs);
    const auto confirmed = QDateTime::fromString(link.value("confirmedAt").toString(), Qt::ISODateWithMs);
    if (!checked.isValid() || !confirmed.isValid() || confirmed < checked) return fail();
    const auto input = link.value("input").toMap();
    qint64 first = 0, end = 0, placement = 0, rate = 0;
    if (input.size() != 12 || !id(input, "candidateId") || !id(input, "audioAssetId") || !hash(input, "audioSha256")
        || !id(input, "shotId") || !id(input, "characterId", false) || !text(input, "text", 100000) || !text(input, "language", 80)
        || !text(input, "speakerKind", 20) || !QStringList{"character", "narration", "unassigned"}.contains(input.value("speakerKind").toString())
        || ((input.value("speakerKind") == "character") != !input.value("characterId").toString().isEmpty())
        || !readAudioInteger(input.value("firstFrame"), &first) || !readAudioInteger(input.value("endFrame"), &end)
        || !readAudioInteger(input.value("sampleRate"), &rate) || rate < 8000 || rate > 96000
        || !readAudioInteger(input.value("placementMilliseconds"), &placement) || end <= first || end > 512LL * 1024 * 1024 || placement > 86400000) return fail();
    const auto cue = link.value("cue").toMap();
    if (link.value("subtitleAssetId").toString().isEmpty()) {
        if (!link.value("subtitleSha256").toString().isEmpty() || !cue.isEmpty()) return fail();
    } else {
        qint64 index = 0, start = 0, stop = 0;
        if (!hash(link, "subtitleSha256") || cue.size() != 5 || !text(cue, "identifier", 100000, false) || !text(cue, "text", 100000)
            || !readAudioInteger(cue.value("index"), &index) || index < 1 || index > 10000
            || !readAudioInteger(cue.value("startMilliseconds"), &start) || !readAudioInteger(cue.value("endMilliseconds"), &stop)
            || stop <= start || stop > 86400000) return fail();
    }
    return true;
}
QVariantMap dialogueMediaLinkState(const ProjectDraft& draft, const DialogueLineDraft& line,
    const DialogueAudioDraft& audio, const QSet<QString>& unavailableAssets)
{
    const auto& link = audio.mediaLink;
    if (link.isEmpty()) return {{"status", "unlinked"}, {"message", QStringLiteral("尚未保存本句的画面／字幕关联。")}, {"link", link}};
    QStringList reasons;
    if (link.value("reviewRequired").toBool() || audio.positionUnresolved || !same(link.value("input").toMap(), dialogueMediaLinkInput(draft, line, audio)))
        reasons.append(QStringLiteral("台词、语言、角色、录音范围或镜头位置已变化，或副本需要重新确认"));
    if (line.speakerKind == "character" && std::none_of(draft.bibleItems.cbegin(), draft.bibleItems.cend(),
        [&](const auto& value) { return value.id == line.characterId && value.itemType == "character"; }))
        reasons.append(QStringLiteral("关联角色已不存在"));
    const ShotDraft* shot = nullptr;
    for (const auto& episode : draft.episodes) if (episode.id == line.episodeId)
        for (const auto& value : episode.shots) if (value.id == audio.shotId) shot = &value;
    for (const auto& kind : {QStringLiteral("video"), QStringLiteral("subtitle")}) {
        const auto assetId = link.value(kind + "AssetId").toString();
        if (assetId.isEmpty()) continue;
        const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& value) { return value.id == assetId; });
        if (!shot || std::none_of(shot->mediaAssets.cbegin(), shot->mediaAssets.cend(), [&](const auto& value) { return value.assetId == assetId; }))
            reasons.append(kind == "video" ? QStringLiteral("视频已不再关联当前镜头") : QStringLiteral("字幕已不再关联当前镜头"));
        if (asset == draft.mediaAssets.cend() || asset->mediaType != kind || asset->sha256 != link.value(kind + "Sha256").toString())
            reasons.append(kind == "video" ? QStringLiteral("视频登记身份已变化或缺失") : QStringLiteral("字幕登记身份已变化或缺失"));
        else if (unavailableAssets.contains(assetId)) reasons.append(kind == "video" ? QStringLiteral("视频原件缺失或大小变化") : QStringLiteral("字幕原件缺失或大小变化"));
    }
    if (unavailableAssets.contains(audio.assetId)) reasons.append(QStringLiteral("录音原件缺失或大小变化"));
    return {{"status", reasons.isEmpty() ? "linked" : "needs_review"}, {"link", link},
        {"message", reasons.isEmpty() ? QStringLiteral("已保存明确的媒体关联；完整摘要与时间结果需重新读取检查。") : reasons.join(QStringLiteral("；"))}};
}
} // 命名空间 sceneforge::project
