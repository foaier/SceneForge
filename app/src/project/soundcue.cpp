#include "soundcue.h"
#include "projectdraft.h"
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& text) { if (error) *error = text; return false; }
bool directionsValid(const QVariantMap& values)
{
    const auto keys = soundDirectionKeys();
    for (auto it = values.cbegin(); it != values.cend(); ++it)
        if (!keys.contains(it.key()) || it.value().metaType().id() != QMetaType::QString || it.value().toString().size() > 4000) return false;
    return true;
}
bool uuidOrEmpty(const QString& value) { return value.isEmpty() || !QUuid::fromString(value).isNull(); }
}
QStringList soundDirectionKeys() { return {"mood", "tempo", "intensity", "duration", "usage"}; }
QVariantMap soundDirectionSnapshot(const SoundCueDraft& cue)
{ return {{"title", cue.title}, {"category", cue.category}, {"directions", cue.directions}}; }
QVariantMap soundCandidateMap(const SoundCandidateDraft& candidate)
{
    auto result = audioClipMap(candidate); result.insert("directionSnapshot", candidate.directionSnapshot); return result;
}
QVariantMap soundCueMap(const SoundCueDraft& cue)
{
    QVariantList candidates;
    for (const auto& candidate : cue.candidates) candidates.append(soundCandidateMap(candidate));
    return {{"id", cue.id}, {"episodeId", cue.episodeId}, {"sceneId", cue.sceneId}, {"shotId", cue.shotId},
        {"category", cue.category}, {"title", cue.title}, {"language", cue.language}, {"directions", cue.directions},
        {"startMilliseconds", cue.startMilliseconds}, {"gain", cue.gain}, {"muted", cue.muted},
        {"duckForDialogue", cue.duckForDialogue}, {"positionUnresolved", cue.positionUnresolved}, {"candidates", candidates}};
}
bool decodeSoundCue(const QVariantMap& value, SoundCueDraft* cue, QString* error)
{
    SoundCueDraft decoded;
    if (value.size() != 14 || value.value("directions").metaType().id() != QMetaType::QVariantMap
        || value.value("candidates").metaType().id() != QMetaType::QVariantList
        || !readAudioInteger(value.value("startMilliseconds"), &decoded.startMilliseconds))
        return fail(error, QStringLiteral("声音条目记录结构无效。"));
    const QList<std::pair<QString, QString SoundCueDraft::*>> fields{
        {"id", &SoundCueDraft::id}, {"episodeId", &SoundCueDraft::episodeId}, {"sceneId", &SoundCueDraft::sceneId},
        {"shotId", &SoundCueDraft::shotId}, {"category", &SoundCueDraft::category}, {"title", &SoundCueDraft::title}, {"language", &SoundCueDraft::language}};
    for (const auto& [key, field] : fields) {
        if (value.value(key).metaType().id() != QMetaType::QString) return fail(error, QStringLiteral("声音条目包含非文本字段。"));
        decoded.*field = value.value(key).toString();
    }
    for (const auto& key : {"muted", "duckForDialogue", "positionUnresolved"})
        if (value.value(key).metaType().id() != QMetaType::Bool) return fail(error, QStringLiteral("声音条目状态无效。"));
    const auto gainType = value.value("gain").metaType().id();
    if (gainType != QMetaType::Double && gainType != QMetaType::Int && gainType != QMetaType::LongLong)
        return fail(error, QStringLiteral("声音音量须为数字。"));
    decoded.gain = value.value("gain").toDouble(); decoded.muted = value.value("muted").toBool();
    decoded.duckForDialogue = value.value("duckForDialogue").toBool(); decoded.positionUnresolved = value.value("positionUnresolved").toBool();
    decoded.directions = value.value("directions").toMap();
    for (const auto& entry : value.value("candidates").toList()) {
        if (entry.metaType().id() != QMetaType::QVariantMap) return fail(error, QStringLiteral("声音候选结构无效。"));
        auto raw = entry.toMap();
        if (raw.value("directionSnapshot").metaType().id() != QMetaType::QVariantMap) return fail(error, QStringLiteral("声音候选缺少要求快照。"));
        SoundCandidateDraft candidate; candidate.directionSnapshot = raw.take("directionSnapshot").toMap();
        if (!decodeAudioClip(raw, &candidate, error)) return false;
        decoded.candidates.append(candidate);
    }
    *cue = std::move(decoded); return true;
}
bool validateSoundCues(const ProjectDraft& draft, QString* error)
{
    QSet<QString> cueIds, candidateIds;
    for (const auto& line : draft.dialogueLines) for (const auto& candidate : line.audioCandidates) candidateIds.insert(candidate.id);
    for (const auto& cue : draft.soundCues) {
        if (QUuid::fromString(cue.id).isNull() || cueIds.contains(cue.id)
            || std::none_of(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& episode) { return episode.id == cue.episodeId; })
            || !uuidOrEmpty(cue.sceneId) || !uuidOrEmpty(cue.shotId) || (!cue.shotId.isEmpty() && cue.sceneId.isEmpty())
            || !QStringList{"music", "ambience", "effect"}.contains(cue.category) || cue.title.trimmed().isEmpty() || cue.title.size() > 200
            || cue.language.size() > 80 || cue.language.trimmed() != cue.language || !directionsValid(cue.directions)
            || cue.startMilliseconds < 0 || cue.startMilliseconds > 86400000 || !std::isfinite(cue.gain) || cue.gain < 0 || cue.gain > 4
            || cue.candidates.size() > 50) return fail(error, QStringLiteral("声音条目的身份、要求、位置或音量无效。"));
        cueIds.insert(cue.id); int accepted = 0;
        for (const auto& candidate : cue.candidates) {
            const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& item) { return item.id == candidate.assetId; });
            if (candidateIds.contains(candidate.id) || asset == draft.mediaAssets.cend()) return fail(error, QStringLiteral("声音候选身份重复或素材登记缺失。"));
            if (!validateAudioClip(candidate, *asset, error)) return false;
            const auto& snapshot = candidate.directionSnapshot;
            if (snapshot.size() != 3 || snapshot.value("title").metaType().id() != QMetaType::QString
                || snapshot.value("title").toString().trimmed().isEmpty() || snapshot.value("title").toString().size() > 200
                || snapshot.value("category").metaType().id() != QMetaType::QString
                || !QStringList{"music", "ambience", "effect"}.contains(snapshot.value("category").toString())
                || snapshot.value("directions").metaType().id() != QMetaType::QVariantMap || !directionsValid(snapshot.value("directions").toMap()))
                return fail(error, QStringLiteral("声音候选的要求快照损坏。"));
            candidateIds.insert(candidate.id); accepted += candidate.status == "accepted";
        }
        if (accepted > 1) return fail(error, QStringLiteral("每个声音条目只能采用一个候选。"));
    }
    return true;
}
const SoundCueDraft* findSoundCue(const ProjectDraft& draft, const QString& id)
{
    const auto it = std::find_if(draft.soundCues.cbegin(), draft.soundCues.cend(), [&](const auto& item) { return item.id == id; });
    return it == draft.soundCues.cend() ? nullptr : &*it;
}
QVariantMap soundCueView(const ProjectDraft& draft, const SoundCueDraft& cue)
{
    auto result = soundCueMap(cue);
    const auto episode = std::find_if(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& item) { return item.id == cue.episodeId; });
    bool missing = episode == draft.episodes.cend();
    if (!missing && !cue.sceneId.isEmpty()) missing = std::none_of(episode->scenes.cbegin(), episode->scenes.cend(), [&](const auto& item) { return item.id == cue.sceneId; });
    if (!missing && !cue.shotId.isEmpty()) missing = std::none_of(episode->shots.cbegin(), episode->shots.cend(), [&](const auto& item) { return item.id == cue.shotId && item.sceneId == cue.sceneId; });
    result.insert("targetMissing", missing);
    return result;
}
void copyEpisodeSoundCues(ProjectDraft* draft, const QString& sourceId, const QString& targetId,
                         const QHash<QString, QString>& scenes, const QHash<QString, QString>& shots,
                         QHash<QString, QString>* cueIds, QHash<QString, QString>* candidateIds)
{
    QList<SoundCueDraft> copies;
    for (auto cue : draft->soundCues) {
        if (cue.episodeId != sourceId) continue;
        const auto oldCueId = cue.id;
        cue.id = QUuid::createUuid().toString(QUuid::WithoutBraces); cue.episodeId = targetId;
        if (cueIds) cueIds->insert(oldCueId, cue.id);
        cue.sceneId = scenes.value(cue.sceneId, cue.sceneId); cue.shotId = shots.value(cue.shotId, cue.shotId);
        for (auto& candidate : cue.candidates) {
            const auto oldCandidateId = candidate.id;
            candidate.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (candidateIds) candidateIds->insert(oldCandidateId, candidate.id);
            if (candidate.status == "accepted") candidate.status = QStringLiteral("candidate");
        }
        copies.append(cue);
    }
    draft->soundCues.append(copies);
}
} // 命名空间 sceneforge::project
