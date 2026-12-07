#include "dialogueaudio.h"
#include "projectdraft.h"
#include "dialoguemedialink.h"
#include "speechprovenance.h"
#include "speechselection.h"
#include "../media/speechplan.h"
#include <QDateTime>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <cmath>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
} // 匿名命名空间

QVariantMap dialogueAudioInput(const ProjectDraft& draft, const DialogueLineDraft& line)
{
    const auto source = dialogueSource(draft, line);
    const auto* original = findDialogueLine(draft, line.originalLineId);
    const auto* voice = effectiveVoiceProfile(draft, line.characterId, line.language, line.episodeId);
    QVariantMap result{{"text", line.text}, {"language", line.language}, {"speakerKind", line.speakerKind},
        {"characterId", line.characterId}, {"delivery", line.delivery}, {"voiceSettings", voice ? voice->settings : QVariantMap{}},
        {"sourceText", source.value("text", QStringLiteral(""))}, {"sourceLanguage", source.value("language", QStringLiteral(""))},
        {"sourceAvailable", line.sourceBlockId.isEmpty() || !source.isEmpty()},
        {"originalText", original ? original->text : QStringLiteral("")}};
    if (voice && !voice->speechSelection.isEmpty()) result.insert("speechSelection", voice->speechSelection);
    if (!line.speechPlan.isEmpty()) result.insert("speechPlan", line.speechPlan);
    return result;
}

QVariantMap dialogueAudioMap(const DialogueAudioDraft& audio)
{
    auto value = audioClipMap(audio);
    value.insert("shotId", audio.shotId);
    value.insert("inputSnapshot", audio.inputSnapshot);
    value.insert("placementMilliseconds", audio.placementMilliseconds);
    value.insert("positionUnresolved", audio.positionUnresolved);
    value.insert("mediaLink", audio.mediaLink);
    // 不为旧候选补写默认字段，避免使已经确认的历史快照失效。
    if (!audio.generation.isEmpty()) value.insert("generation", audio.generation);
    if (audio.mixSettings != DialogueMixSettings{}) value.insert("mixSettings", dialogueMixSettingsMap(audio.mixSettings));
    return value;
}

bool decodeDialogueAudio(const QVariantMap& value, DialogueAudioDraft* audio, QString* error)
{
    DialogueAudioDraft decoded;
    if (value.contains("mixSettings") && !decodeDialogueMixSettings(value.value("mixSettings"), &decoded.mixSettings, error)) return false;
    if (value.contains("generation")) {
        if (value.value("generation").metaType().id() != QMetaType::QVariantMap || value.value("generation").toMap().isEmpty())
            return fail(error, QStringLiteral("生成来源字段不能为空或类型错误。"));
        decoded.generation = value.value("generation").toMap();
        if (!validateSpeechProvenance(decoded.generation, error)) return false;
    }
    if (value.size() != 16 + (value.contains("generation") ? 1 : 0) + (value.contains("mixSettings") ? 1 : 0) || value.value("inputSnapshot").metaType().id() != QMetaType::QVariantMap
        || value.value("mediaLink").metaType().id() != QMetaType::QVariantMap
        || value.value("shotId").metaType().id() != QMetaType::QString
        || value.value("positionUnresolved").metaType().id() != QMetaType::Bool
        || !readAudioInteger(value.value("placementMilliseconds"), &decoded.placementMilliseconds))
        return fail(error, QStringLiteral("对白音频记录结构无效。"));
    auto common = value;
    common.remove("generation");
    common.remove("mixSettings");
    for (const auto& key : {"shotId", "inputSnapshot", "placementMilliseconds", "positionUnresolved", "mediaLink"}) common.remove(key);
    if (!decodeAudioClip(common, &decoded, error)) return false;
    decoded.shotId = value.value("shotId").toString();
    decoded.inputSnapshot = value.value("inputSnapshot").toMap();
    decoded.positionUnresolved = value.value("positionUnresolved").toBool();
    decoded.mediaLink = value.value("mediaLink").toMap();
    if (!validateDialogueMediaLink(decoded.mediaLink, error)) return false;
    *audio = std::move(decoded);
    return true;
}

bool validateDialogueAudio(const ProjectDraft& draft, QString* error)
{
    QSet<QString> ids;
    for (const auto& line : draft.dialogueLines) {
        int accepted = 0;
        if (line.audioCandidates.size() > 50) return fail(error, QStringLiteral("每句最多保留 50 个音频候选。"));
        for (const auto& audio : line.audioCandidates) {
            const auto asset = std::find_if(draft.mediaAssets.cbegin(), draft.mediaAssets.cend(), [&](const auto& item) { return item.id == audio.assetId; });
            if (ids.contains(audio.id) || asset == draft.mediaAssets.cend()
                || (!audio.shotId.isEmpty() && QUuid::fromString(audio.shotId).isNull())
                || audio.placementMilliseconds < 0 || audio.placementMilliseconds > 24LL * 60 * 60 * 1000 || !validDialogueMixSettings(audio.mixSettings))
                return fail(error, QStringLiteral("对白音频的身份、素材或时间位置无效。"));
            if (!validateAudioClip(audio, *asset, error) || !validateDialogueMediaLink(audio.mediaLink, error)) return false;
            if (!validateSpeechProvenance(audio.generation, error)) return false;
            if (!audio.generation.isEmpty() && (asset->sourceType != "generated" || asset->format != "wav"))
                return fail(error, QStringLiteral("生成语音的来源与原件类型不一致。"));
            const auto& snapshot = audio.inputSnapshot;
            if (!audio.generation.isEmpty() && (QJsonObject::fromVariantMap(audio.generation.value("speechPlan").toMap()) != QJsonObject::fromVariantMap(snapshot.value("speechPlan").toMap())
                || !media::speechPlanMatches(audio.generation.value("speechPlan").toMap(), snapshot.value("text").toString(), snapshot.value("language").toString())))
                return fail(error, QStringLiteral("生成来源的朗读控制与台词输入快照不一致。"));
            if (snapshot.contains("speechSelection") && (snapshot.value("speechSelection").metaType().id() != QMetaType::QVariantMap
                || snapshot.value("speechSelection").toMap().isEmpty() || !validateSpeechSelection(snapshot.value("speechSelection").toMap(), error)))
                return fail(error, QStringLiteral("音频的角色声音选择快照损坏。"));
            if (snapshot.contains("speechPlan") && (snapshot.value("speechPlan").metaType().id() != QMetaType::QVariantMap
                || snapshot.value("speechPlan").toMap().isEmpty() || !media::validateSpeechPlan(snapshot.value("speechPlan").toMap(), error)))
                return fail(error, QStringLiteral("音频的朗读控制快照损坏。"));
            if (snapshot.size() != 10 + (snapshot.contains("speechSelection") ? 1 : 0) + (snapshot.contains("speechPlan") ? 1 : 0) || snapshot.value("delivery").metaType().id() != QMetaType::QVariantMap
                || snapshot.value("voiceSettings").metaType().id() != QMetaType::QVariantMap
                || snapshot.value("sourceAvailable").metaType().id() != QMetaType::Bool)
                return fail(error, QStringLiteral("音频关联的台词快照损坏。"));
            for (const auto& key : {"text", "language", "speakerKind", "characterId", "sourceText", "sourceLanguage", "originalText"})
                if (snapshot.value(key).metaType().id() != QMetaType::QString || snapshot.value(key).toString().size() > 100000)
                    return fail(error, QStringLiteral("音频关联的台词快照字段无效。"));
            const auto kind = snapshot.value("speakerKind").toString();
            const auto character = snapshot.value("characterId").toString();
            if (snapshot.value("text").toString().trimmed().isEmpty() || snapshot.value("language").toString().trimmed().isEmpty()
                || !QStringList{"character", "narration", "unassigned"}.contains(kind)
                || (kind == "character" ? QUuid::fromString(character).isNull() : !character.isEmpty()))
                return fail(error, QStringLiteral("音频关联的台词快照缺少正文、语言或有效说话人身份。"));
            if (!validateDialogueDelivery(snapshot.value("delivery").toMap(), error)
                || !validateVoiceSettings(snapshot.value("voiceSettings").toMap(), error)) return false;
            ids.insert(audio.id);
            accepted += audio.status == "accepted";
        }
        if (accepted > 1) return fail(error, QStringLiteral("同一句对白只能采用一个音频候选。"));
    }
    return true;
}

QVariantMap dialogueAudioView(const ProjectDraft& draft, const DialogueLineDraft& line, const DialogueAudioDraft& audio)
{
    auto result = dialogueAudioMap(audio);
    const auto source = dialogueSource(draft, line);
    const auto* original = findDialogueLine(draft, line.originalLineId);
    const bool sourceChanged = !line.sourceBlockId.isEmpty() && (source.isEmpty() || source.value("text") != line.sourceText
        || source.value("language") != line.sourceLanguage || source.value("blockType") != line.sourceBlockType || source.value("sceneId") != line.sceneId);
    const bool translationChanged = !line.originalLineId.isEmpty() && (!original || original->text != line.originalText);
    const bool characterMissing = line.speakerKind == "character" && std::none_of(draft.bibleItems.cbegin(), draft.bibleItems.cend(),
        [&](const auto& item) { return item.id == line.characterId && item.itemType == "character"; });
    result.insert("stale", sourceChanged || translationChanged || characterMissing
        || QJsonObject::fromVariantMap(audio.inputSnapshot) != QJsonObject::fromVariantMap(dialogueAudioInput(draft, line)));
    const auto* voice = effectiveVoiceProfile(draft, line.characterId, line.language, line.episodeId);
    // 仅比较可追溯的生成参数；没有生成身份的录音不能推断音色相符。
    result.insert("voiceSelectionStatus", !voice || voice->speechSelection.isEmpty() ? "none"
        : audio.generation.isEmpty() ? "unknown"
        : QJsonObject::fromVariantMap(speechSelectionFromGeneration(audio.generation)) == QJsonObject::fromVariantMap(voice->speechSelection)
            ? "matching" : "different");
    const auto episode = std::find_if(draft.episodes.cbegin(), draft.episodes.cend(), [&](const auto& item) { return item.id == line.episodeId; });
    result.insert("shotMissing", !audio.shotId.isEmpty() && (episode == draft.episodes.cend()
        || std::none_of(episode->shots.cbegin(), episode->shots.cend(), [&](const auto& shot) { return shot.id == audio.shotId; })));
    result.insert("durationMilliseconds", audio.format.durationMilliseconds());
    result.insert("clipStartSeconds", double(audio.firstFrame) / audio.format.sampleRate);
    result.insert("clipEndSeconds", double(audio.endFrame) / audio.format.sampleRate);
    return result;
}
} // 命名空间 sceneforge::project
