#include "subtitletrack.h"
#include "projectdraft.h"
#include "dialoguemedialink.h"
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
QString newId() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
bool string(const QVariantMap& map, const char* key, int limit, bool optional = false)
{
    const auto value = map.value(QLatin1String(key));
    return value.metaType().id() == QMetaType::QString && value.toString().size() <= limit
        && (optional || !value.toString().trimmed().isEmpty());
}
bool identity(const QVariantMap& map, const char* key, bool optional = false)
{
    return string(map, key, 80, optional) && ((optional && map.value(QLatin1String(key)).toString().isEmpty())
        || !QUuid::fromString(map.value(QLatin1String(key)).toString()).isNull());
}
bool same(const QVariantMap& a, const QVariantMap& b)
{ return QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
}
QVariantMap subtitleSegmentMap(const SubtitleSegmentDraft& s)
{
    return {{"id", s.id}, {"revisionId", s.revisionId}, {"text", s.text}, {"dialogueId", s.dialogueId},
        {"candidateId", s.candidateId}, {"confirmedRevisionId", s.confirmedRevisionId},
        {"startMilliseconds", s.startMilliseconds}, {"endMilliseconds", s.endMilliseconds}, {"sourceSnapshot", s.sourceSnapshot},
        {"speakerLabel", s.speakerLabel}, {"kind", s.kind}, {"sourceCueIdentifier", s.sourceCueIdentifier}};
}
QVariantMap subtitleTrackMap(const SubtitleTrackDraft& t)
{
    QVariantList segments;
    for (const auto& segment : t.segments) segments.append(subtitleSegmentMap(segment));
    return {{"id", t.id}, {"episodeId", t.episodeId}, {"language", t.language}, {"shotId", t.shotId},
        {"revisionId", t.revisionId}, {"positionUnresolved", t.positionUnresolved}, {"segments", segments}};
}
bool decodeSubtitleTrack(const QVariantMap& value, SubtitleTrackDraft* track, QString* error)
{
    const auto fail = [&] { if (error) *error = QStringLiteral("字幕轨身份、修订或段落内容损坏，原记录已保留。"); return false; };
    if (value.size() != 7 || !identity(value, "id") || !identity(value, "episodeId") || !identity(value, "shotId", true)
        || !identity(value, "revisionId") || !string(value, "language", 80)
        || value.value("positionUnresolved").metaType().id() != QMetaType::Bool
        || value.value("segments").metaType().id() != QMetaType::QVariantList) return fail();
    SubtitleTrackDraft result;
    result.id = value.value("id").toString(); result.episodeId = value.value("episodeId").toString();
    result.shotId = value.value("shotId").toString(); result.language = value.value("language").toString();
    result.revisionId = value.value("revisionId").toString(); result.positionUnresolved = value.value("positionUnresolved").toBool();
    const auto segments = value.value("segments").toList();
    if (segments.size() > 10000) return fail();
    for (const auto& entry : segments) {
        if (entry.metaType().id() != QMetaType::QVariantMap) return fail();
        const auto s = entry.toMap();
        SubtitleSegmentDraft segment;
        const bool legacyFormat = s.size() == 9;
        const bool extendedFormat = s.size() == 11;
        if ((!legacyFormat && !extendedFormat && s.size() != 12) || !identity(s, "id") || !identity(s, "revisionId")
            || !identity(s, "dialogueId", true) || !identity(s, "candidateId", true)
            || (s.value("dialogueId").toString().isEmpty() != s.value("candidateId").toString().isEmpty())
            || !identity(s, "confirmedRevisionId", true) || !string(s, "text", 100000)
            || s.value("sourceSnapshot").metaType().id() != QMetaType::QVariantMap
            || (!legacyFormat && (!string(s, "speakerLabel", 200, true)
                || !QStringList{"dialogue", "transcript", "accessibility", "publishing"}.contains(s.value("kind").toString())))
            || (!legacyFormat && !extendedFormat && !string(s, "sourceCueIdentifier", 500, true))
            || !readAudioInteger(s.value("startMilliseconds"), &segment.startMilliseconds)
            || !readAudioInteger(s.value("endMilliseconds"), &segment.endMilliseconds)
            || segment.endMilliseconds <= segment.startMilliseconds || segment.endMilliseconds > 86400000) return fail();
        segment.id = s.value("id").toString(); segment.revisionId = s.value("revisionId").toString();
        segment.dialogueId = s.value("dialogueId").toString(); segment.candidateId = s.value("candidateId").toString();
        segment.confirmedRevisionId = s.value("confirmedRevisionId").toString(); segment.text = s.value("text").toString();
        segment.sourceSnapshot = s.value("sourceSnapshot").toMap();
        if (!legacyFormat) { segment.speakerLabel = s.value("speakerLabel").toString(); segment.kind = s.value("kind").toString(); }
        if (!legacyFormat && !extendedFormat) segment.sourceCueIdentifier = s.value("sourceCueIdentifier").toString();
        if (segment.dialogueId.isEmpty() && (!segment.sourceSnapshot.isEmpty() || !segment.confirmedRevisionId.isEmpty())) return fail();
        // 快照只允许本产品定义的对白/录音输入，防止未知字段被悄悄保留或带入资料包。
        if (!segment.sourceSnapshot.isEmpty()) {
            auto snapshot = segment.sourceSnapshot;
            if (snapshot.size() != 12 || !identity(snapshot, "candidateId") || !identity(snapshot, "audioAssetId")
                || !identity(snapshot, "shotId", true) || !identity(snapshot, "characterId", true)
                || !string(snapshot, "text", 100000) || !string(snapshot, "language", 80)
                || !string(snapshot, "speakerKind", 20) || !string(snapshot, "audioSha256", 64)) return fail();
            const auto hash = snapshot.value("audioSha256").toString();
            if (hash.size() != 64 || std::any_of(hash.cbegin(), hash.cend(), [](QChar c) { return !(c >= '0' && c <= '9') && !(c >= 'a' && c <= 'f'); })) return fail();
            qint64 first = 0, end = 0, rate = 0, placement = 0;
            if (!readAudioInteger(snapshot.value("firstFrame"), &first) || !readAudioInteger(snapshot.value("endFrame"), &end)
                || !readAudioInteger(snapshot.value("sampleRate"), &rate) || !readAudioInteger(snapshot.value("placementMilliseconds"), &placement)
                || end <= first || end > 512LL * 1024 * 1024 || rate < 8000 || rate > 96000 || placement > 86400000
                || !QStringList{"character", "narration", "unassigned"}.contains(snapshot.value("speakerKind").toString())
                || ((snapshot.value("speakerKind") == "character") != !snapshot.value("characterId").toString().isEmpty())) return fail();
        } else if (!segment.confirmedRevisionId.isEmpty()) return fail();
        result.segments.append(segment);
    }
    *track = std::move(result); return true;
}
bool validateSubtitleTracks(const ProjectDraft& draft, QString* error)
{
    QSet<QString> identities;
    for (const auto& track : draft.subtitleTracks) {
        SubtitleTrackDraft decoded;
        if (!decodeSubtitleTrack(subtitleTrackMap(track), &decoded, error)) return false;
        if (identities.contains(track.id) || std::none_of(draft.episodes.cbegin(), draft.episodes.cend(),
            [&](const auto& episode) { return episode.id == track.episodeId; })) {
            if (error) *error = QStringLiteral("字幕轨身份重复或所属剧集不存在。"); return false;
        }
        identities.insert(track.id);
        for (const auto& segment : track.segments) {
            if (identities.contains(segment.id)) { if (error) *error = QStringLiteral("字幕段身份重复。"); return false; }
            identities.insert(segment.id);
        }
    }
    return true;
}
QVariantMap currentSubtitleSource(const ProjectDraft& draft, const SubtitleTrackDraft& track, const SubtitleSegmentDraft& segment)
{
    const auto* line = findDialogueLine(draft, segment.dialogueId);
    if (!line || line->episodeId != track.episodeId || line->language != track.language) return {};
    for (const auto& audio : line->audioCandidates)
        if (audio.id == segment.candidateId && audio.shotId == track.shotId)
            return dialogueMediaLinkInput(draft, *line, audio);
    return {};
}
QVariantMap subtitleSegmentView(const ProjectDraft& draft, const SubtitleTrackDraft& track, const SubtitleSegmentDraft& segment)
{
    auto view = subtitleSegmentMap(segment);
    const auto source = currentSubtitleSource(draft, track, segment);
    QStringList reasons;
    const bool independent = segment.dialogueId.isEmpty();
    if (!independent && segment.confirmedRevisionId != segment.revisionId) reasons.append(QStringLiteral("当前字幕修订尚未确认与配音的对应关系"));
    if (!independent && source.isEmpty()) reasons.append(QStringLiteral("原对白、语言或录音范围已移除或变化"));
    else if (!same(source, segment.sourceSnapshot)) reasons.append(QStringLiteral("对白、角色或录音内容已变化"));
    if (track.positionUnresolved) reasons.append(QStringLiteral("字幕时间零点需要重新定位"));
    const auto* line = findDialogueLine(draft, segment.dialogueId);
    QString speaker = segment.speakerLabel.trimmed().isEmpty() ? QStringLiteral("说话人待确认") : segment.speakerLabel;
    if (line) {
        const auto lineView = dialogueLineView(draft, *line);
        if (segment.speakerLabel.trimmed().isEmpty()) {
            speaker = line->speakerKind == "narration" ? QStringLiteral("旁白") : lineView.value("characterName").toString();
            if (speaker.isEmpty()) speaker = QStringLiteral("说话人待确认");
        }
        if (lineView.value("characterMissing").toBool() || line->speakerKind == "unassigned") reasons.append(QStringLiteral("说话人待确认"));
        if (lineView.value("sourceStatus") == "changed" || lineView.value("sourceStatus") == "missing" || lineView.value("translationStale").toBool())
            reasons.append(QStringLiteral("对白的剧本来源或译文需要复查"));
        for (const auto& audio : line->audioCandidates) if (audio.id == segment.candidateId) {
            if (audio.status != "accepted") reasons.append(QStringLiteral("关联录音已不再采用"));
            if (audio.positionUnresolved) reasons.append(QStringLiteral("关联录音位置需要复查"));
            if (dialogueAudioView(draft, *line, audio).value("stale").toBool()) reasons.append(QStringLiteral("关联录音与当前台词或声音设定不同，需试听复查"));
        }
    }
    if (!track.shotId.isEmpty()) {
        bool exists = false;
        for (const auto& episode : draft.episodes) if (episode.id == track.episodeId)
            for (const auto& shot : episode.shots) exists = exists || shot.id == track.shotId;
        if (!exists) reasons.append(QStringLiteral("原镜头已不存在"));
    }
    QStringList differences;
    if (!source.isEmpty()) {
        if (segment.text != source.value("text").toString()) differences.append(QStringLiteral("字幕与表演台词不同，请试听确认语义"));
        const auto start = source.value("placementMilliseconds").toLongLong();
        const auto rate = source.value("sampleRate").toLongLong();
        const auto frames = source.value("endFrame").toLongLong() - source.value("firstFrame").toLongLong();
        const auto end = start + (frames * 1000 + rate - 1) / rate;
        if (segment.startMilliseconds != start || segment.endMilliseconds != end) differences.append(QStringLiteral("字幕与录音起止时间不同"));
    }
    for (const auto& other : track.segments) if (other.id != segment.id && other.startMilliseconds < segment.endMilliseconds
        && segment.startMilliseconds < other.endMilliseconds) { differences.append(QStringLiteral("与同轨其他字幕重叠")); break; }
    const auto duration = segment.endMilliseconds - segment.startMilliseconds;
    const auto lines = segment.text.split(QLatin1Char('\n'));
    if (duration < 500) differences.append(QStringLiteral("产品建议：显示时间少于 0.5 秒，请人工复核可读性"));
    const qsizetype characterCount = segment.text.toUcs4().size();
    const double readingRate = characterCount * 1000.0 / duration;
    const int suggestedCharacterLimit = int(duration * 20 / 1000);
    const int overlengthStartCharacter = characterCount > suggestedCharacterLimit
        ? suggestedCharacterLimit + 1 : 0;
    if (overlengthStartCharacter > 0) {
        differences.append(QStringLiteral("产品建议：阅读速度约 %1 字符/秒，超过 20 字符/秒；按此参考值从第 %2 个字符起超出，请人工判断是否缩短、延长或拆分")
            .arg(readingRate, 0, 'f', 1).arg(overlengthStartCharacter));
    }
    if (lines.size() > 2 || std::any_of(lines.cbegin(), lines.cend(), [](const auto& line) { return line.size() > 42; }))
        differences.append(QStringLiteral("产品建议：字幕行长或行数较大，请检查换行和画面安全区"));
    if (independent && segment.kind == QStringLiteral("dialogue") && segment.speakerLabel.trimmed().isEmpty())
        reasons.append(QStringLiteral("说话人待确认"));
    view.insert("independent", independent);
    view.insert("status", reasons.isEmpty() ? "reviewed" : "needs_review");
    view.insert("message", reasons.isEmpty() ? QStringLiteral("已确认当前修订的对应关系；实际音画与口型仍需检查。") : reasons.join(QStringLiteral("；")));
    view.insert("differences", differences.join(QStringLiteral("；"))); view.insert("speaker", speaker); view.insert("currentSource", source);
    view.insert("characterCount", characterCount);
    view.insert("suggestedCharacterLimit", suggestedCharacterLimit);
    view.insert("overlengthStartCharacter", overlengthStartCharacter);
    view.insert("readingRateCharactersPerSecond", readingRate);
    return view;
}
QVariantMap subtitleTrackView(const ProjectDraft& draft, const SubtitleTrackDraft& track)
{
    auto view = subtitleTrackMap(track); QVariantList segments;
    for (const auto& segment : track.segments) segments.append(subtitleSegmentView(draft, track, segment));
    view.insert("segments", segments);
    QString label = track.shotId.isEmpty() ? QStringLiteral("本集零点") : QStringLiteral("原镜头已移除");
    for (const auto& episode : draft.episodes) if (episode.id == track.episodeId)
        for (const auto& shot : episode.shots) if (shot.id == track.shotId) label = QStringLiteral("镜头 ") + shot.title + QStringLiteral(" 零点");
    view.insert("coordinateLabel", label); return view;
}
QHash<QString, QString> copyEpisodeSubtitles(ProjectDraft* draft, const QString& sourceId, const QString& targetId,
                         const QHash<QString, QString>& lines, const QHash<QString, QString>& shots)
{
    QList<SubtitleTrackDraft> copies; QHash<QString, QString> identities;
    for (auto track : draft->subtitleTracks) if (track.episodeId == sourceId) {
        const auto originalId = track.id;
        track.id = newId(); identities.insert(originalId, track.id); track.revisionId = newId(); track.episodeId = targetId;
        track.shotId = shots.value(track.shotId, track.shotId);
        for (auto& segment : track.segments) {
            const auto* original = findDialogueLine(*draft, segment.dialogueId);
            const auto* copied = findDialogueLine(*draft, lines.value(segment.dialogueId));
            if (original && copied) for (qsizetype i = 0; i < original->audioCandidates.size(); ++i)
                if (original->audioCandidates[i].id == segment.candidateId && i < copied->audioCandidates.size()) segment.candidateId = copied->audioCandidates[i].id;
            segment.dialogueId = lines.value(segment.dialogueId, segment.dialogueId);
            segment.id = newId(); segment.revisionId = newId(); segment.confirmedRevisionId.clear();
            // 保留旧对照文字，副本需要显式复核，不将重映射当成已经确认。
        }
        copies.append(track);
    }
    draft->subtitleTracks.append(copies);
    return identities;
}
void relocateSubtitleTracks(ProjectDraft* draft, const QString& sourceEpisode, const QString& targetEpisode, bool merge)
{
    QList<SubtitleTrackDraft> splitTracks;
    for (auto& track : draft->subtitleTracks) if (track.episodeId == sourceEpisode) {
        bool moved = merge;
        for (const auto& episode : draft->episodes) if (episode.id == targetEpisode)
            for (const auto& shot : episode.shots) moved = moved || shot.id == track.shotId;
        if (moved) {
            track.episodeId = targetEpisode; track.revisionId = newId();
            if (track.shotId.isEmpty()) track.positionUnresolved = true;
            for (auto& segment : track.segments) segment.confirmedRevisionId.clear();
        } else if (!merge && track.shotId.isEmpty()) {
            auto split = track;
            split.segments.clear();
            for (const auto& segment : track.segments) {
                const auto* line = findDialogueLine(*draft, segment.dialogueId);
                if (line && line->episodeId == targetEpisode) split.segments.append(segment);
            }
            if (!split.segments.isEmpty()) {
                // 整轨移动沿用轨身份；部分拆分创建新轨，段身份始终随内容移动。
                if (split.segments.size() != track.segments.size()) split.id = newId();
                split.episodeId = targetEpisode; split.positionUnresolved = true; split.revisionId = newId();
                for (auto& segment : split.segments) segment.confirmedRevisionId.clear();
                track.segments.removeIf([&](const auto& segment) {
                    const auto* line = findDialogueLine(*draft, segment.dialogueId);
                    return line && line->episodeId == targetEpisode;
                });
                track.revisionId = newId(); splitTracks.append(split);
            }
        }
    }
    draft->subtitleTracks.removeIf([](const auto& track) { return track.segments.isEmpty(); });
    draft->subtitleTracks.append(splitTracks);
}
} // 命名空间 sceneforge::project
