#include "dialogueline.h"
#include "projectdraft.h"
#include "scriptcatalog.h"
#include "../media/speechplan.h"

#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
using Field = QString DialogueLineDraft::*;
const QList<std::pair<QString, Field>>& fields()
{
    static const QList<std::pair<QString, Field>> result{
        {"id", &DialogueLineDraft::id}, {"episodeId", &DialogueLineDraft::episodeId},
        {"sourceBlockId", &DialogueLineDraft::sourceBlockId}, {"sourceVersionId", &DialogueLineDraft::sourceVersionId},
        {"sourceText", &DialogueLineDraft::sourceText}, {"sourceLanguage", &DialogueLineDraft::sourceLanguage},
        {"sourceBlockType", &DialogueLineDraft::sourceBlockType}, {"sceneId", &DialogueLineDraft::sceneId},
        {"originalLineId", &DialogueLineDraft::originalLineId}, {"originalText", &DialogueLineDraft::originalText},
        {"language", &DialogueLineDraft::language}, {"text", &DialogueLineDraft::text},
        {"speakerKind", &DialogueLineDraft::speakerKind}, {"characterId", &DialogueLineDraft::characterId}};
    return result;
}
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
} // 匿名命名空间

QStringList dialogueDeliveryKeys()
{
    return {"tone", "emotion", "pauses", "emphasis", "pronunciation", "pace"};
}

bool validateDialogueDelivery(const QVariantMap& delivery, QString* error)
{
    const auto keys = dialogueDeliveryKeys();
    for (auto it = delivery.cbegin(); it != delivery.cend(); ++it)
        if (!keys.contains(it.key()) || it.value().metaType().id() != QMetaType::QString
            || it.value().toString().size() > 4000)
            return fail(error, QStringLiteral("对白表达要求只能包含已知文本字段，每项不超过 4000 字符。"));
    return true;
}

bool validateTranslationSettings(const QVariantMap& settings, QString* error)
{
    if (settings.isEmpty()) return true;
    const auto numeric = [](const QVariant& value, qint64 minimum, qint64 maximum) {
        bool ok = false;
        const double number = value.toDouble(&ok);
        return value.metaType().id() != QMetaType::QString && value.metaType().id() != QMetaType::Bool
            && ok && number >= minimum && number <= maximum && number == qint64(number);
    };
    if (settings.keys() != QStringList{"characterLimit", "purpose", "targetDurationMilliseconds"}
        || settings.value("purpose").metaType().id() != QMetaType::QString
        || !QStringList{"literal", "natural", "localized", "length_limited"}.contains(settings.value("purpose").toString())
        || !numeric(settings.value("characterLimit"), 1, 100000)
        || !numeric(settings.value("targetDurationMilliseconds"), 0, 86400000))
        return fail(error, QStringLiteral("翻译目的、字符上限或目标时长无效，原内容已保留。"));
    return true;
}

QVariantMap dialogueLineMap(const DialogueLineDraft& line)
{
    QVariantMap result;
    for (const auto& [key, field] : fields()) result.insert(key, line.*field);
    result.insert("delivery", line.delivery);
    QVariantList audio;
    for (const auto& candidate : line.audioCandidates) audio.append(dialogueAudioMap(candidate));
    result.insert("audioCandidates", audio);
    result.insert("translationStatus", line.translationStatus);
    if (!line.translationSettings.isEmpty()) result.insert("translationSettings", line.translationSettings);
    if (!line.speechPlan.isEmpty()) result.insert("speechPlan", line.speechPlan);
    return result;
}

bool decodeDialogueLine(const QVariantMap& value, DialogueLineDraft* line, QString* error)
{
    const bool hasTranslationStatus = value.contains("translationStatus");
    if (value.size() != fields().size() + 2 + (value.contains("speechPlan") ? 1 : 0) + (hasTranslationStatus ? 1 : 0)
        + (value.contains("translationSettings") ? 1 : 0)
        || value.value("delivery").metaType().id() != QMetaType::QVariantMap
        || value.value("audioCandidates").metaType().id() != QMetaType::QVariantList)
        return fail(error, QStringLiteral("对白记录结构已损坏，原数据已保留。"));
    DialogueLineDraft decoded;
    if (value.contains("speechPlan")) {
        decoded.speechPlan = value.value("speechPlan").toMap();
        if (value.value("speechPlan").metaType().id() != QMetaType::QVariantMap || decoded.speechPlan.isEmpty()
            || !media::validateSpeechPlan(decoded.speechPlan, error)) return fail(error, QStringLiteral("对白朗读控制记录损坏。"));
    }
    for (const auto& [key, field] : fields()) {
        if (value.value(key).metaType().id() != QMetaType::QString)
            return fail(error, QStringLiteral("对白记录包含缺失或非文本字段，原数据已保留。"));
        decoded.*field = value.value(key).toString();
    }
    decoded.delivery = value.value("delivery").toMap();
    if (value.contains("translationSettings")) {
        if (value.value("translationSettings").metaType().id() != QMetaType::QVariantMap)
            return fail(error, QStringLiteral("翻译目的记录已损坏，原数据已保留。"));
        decoded.translationSettings = value.value("translationSettings").toMap();
        if (!validateTranslationSettings(decoded.translationSettings, error)) return false;
    }
    decoded.translationStatus = hasTranslationStatus ? value.value("translationStatus").toString()
        : decoded.originalLineId.isEmpty() ? QStringLiteral("not_applicable") : QStringLiteral("accepted");
    if (hasTranslationStatus && value.value("translationStatus").metaType().id() != QMetaType::QString)
        return fail(error, QStringLiteral("译文候选状态无效，原数据已保留。"));
    if (!validateDialogueDelivery(decoded.delivery, error)) return false;
    for (const auto& audioValue : value.value("audioCandidates").toList()) {
        DialogueAudioDraft audio;
        if (audioValue.metaType().id() != QMetaType::QVariantMap || !decodeDialogueAudio(audioValue.toMap(), &audio, error)) return false;
        decoded.audioCandidates.append(audio);
    }
    *line = std::move(decoded);
    return true;
}

const DialogueLineDraft* findDialogueLine(const ProjectDraft& draft, const QString& id)
{
    const auto found = std::find_if(draft.dialogueLines.cbegin(), draft.dialogueLines.cend(),
        [&](const auto& line) { return line.id == id; });
    return found == draft.dialogueLines.cend() ? nullptr : &*found;
}

QVariantMap dialogueSource(const ProjectDraft& draft, const DialogueLineDraft& line)
{
    for (const auto& episode : draft.episodes) {
        if (episode.id != line.episodeId) continue;
        const QList<ScriptBlockDraft>* blocks = &episode.scriptBlocks;
        QString language = episode.brief.language;
        if (!line.sourceVersionId.isEmpty()) {
            const auto version = std::find_if(episode.scriptVersions.cbegin(), episode.scriptVersions.cend(),
                [&](const auto& item) { return item.id == line.sourceVersionId; });
            if (version == episode.scriptVersions.cend()) return {};
            blocks = &version->blocks;
            language = version->language;
        }
        for (const auto& block : *blocks)
            if (block.id == line.sourceBlockId)
                return {{"text", block.text}, {"language", language}, {"blockType", block.blockType}, {"sceneId", block.sceneId}};
    }
    return {};
}

QVariantMap dialogueLineView(const ProjectDraft& draft, const DialogueLineDraft& line)
{
    auto result = dialogueLineMap(line);
    const auto source = dialogueSource(draft, line);
    const bool changed = !source.isEmpty() && (source.value("text").toString() != line.sourceText
        || source.value("language").toString() != line.sourceLanguage
        || source.value("blockType").toString() != line.sourceBlockType
        || source.value("sceneId").toString() != line.sceneId);
    result.insert("currentSource", source);
    result.insert("sourceStatus", line.sourceBlockId.isEmpty() ? "manual" : source.isEmpty() ? "missing" : changed ? "changed" : "current");
    const auto* original = findDialogueLine(draft, line.originalLineId);
    result.insert("currentOriginalText", original ? original->text : QString{});
    result.insert("translationStale", !line.originalLineId.isEmpty() && (!original || original->text != line.originalText));
    QString characterName;
    for (const auto& item : draft.bibleItems)
        if (item.id == line.characterId && item.itemType == "character") characterName = item.name;
    result.insert("characterMissing", line.speakerKind == "character" && characterName.isEmpty());
    result.insert("characterName", characterName);
    const auto* profile = effectiveVoiceProfile(draft, line.characterId, line.language, line.episodeId);
    result.insert("voiceSettings", profile ? profile->settings : QVariantMap{});
    return result;
}

bool validateDialogueLines(const ProjectDraft& draft, QString* error)
{
    QSet<QString> ids, episodes;
    for (const auto& episode : draft.episodes) episodes.insert(episode.id);
    for (const auto& line : draft.dialogueLines) {
        if (QUuid::fromString(line.id).isNull() || ids.contains(line.id) || !episodes.contains(line.episodeId)
            || line.language.trimmed().isEmpty() || line.language.size() > 80 || line.language != line.language.trimmed()
            || line.text.trimmed().isEmpty() || line.text.size() > 100000 || line.sourceText.size() > 100000
            || line.originalText.size() > 100000 || line.sourceLanguage.size() > 80
            || !QStringList{"unassigned", "narration", "character"}.contains(line.speakerKind)
            || (line.speakerKind == "character") != !line.characterId.isEmpty())
            return fail(error, QStringLiteral("对白的身份、语言、台词或说话人无效，原内容已保留。"));
        if (line.originalLineId.isEmpty() ? line.translationStatus != QStringLiteral("not_applicable")
            : !QStringList{QStringLiteral("candidate"), QStringLiteral("accepted"), QStringLiteral("rejected")}.contains(line.translationStatus))
            return fail(error, QStringLiteral("原始对白或译文候选状态无效，原内容已保留。"));
        for (const auto& id : {line.sourceBlockId, line.sourceVersionId, line.sceneId, line.originalLineId, line.characterId})
            if (!id.isEmpty() && QUuid::fromString(id).isNull())
                return fail(error, QStringLiteral("对白关联身份无效，原内容已保留。"));
        if (line.sourceBlockId.isEmpty() && (!line.sourceVersionId.isEmpty() || !line.sourceText.isEmpty()
            || !line.sourceLanguage.isEmpty() || !line.sourceBlockType.isEmpty() || !line.sceneId.isEmpty()))
            return fail(error, QStringLiteral("手工对白不能携带不完整的剧本来源。"));
        if (!line.sourceBlockId.isEmpty() && (line.sourceLanguage.trimmed().isEmpty()
            || !scriptcatalog::isBlockType(line.sourceBlockType)))
            return fail(error, QStringLiteral("对白来源的语言或段落类型无效。"));
        if (line.originalLineId.isEmpty() && !line.originalText.isEmpty())
            return fail(error, QStringLiteral("原始对白不能携带无关联的译文来源。"));
        if (!line.originalLineId.isEmpty()) {
            const auto* original = findDialogueLine(draft, line.originalLineId);
            if (!original || original->id == line.id || !original->originalLineId.isEmpty() || original->episodeId != line.episodeId)
                return fail(error, QStringLiteral("译文必须关联本集的一条原始对白，不能形成循环或跨集关联。"));
        }
        if (!validateDialogueDelivery(line.delivery, error) || !validateTranslationSettings(line.translationSettings, error)
            || !media::validateSpeechPlan(line.speechPlan, error)) return false;
        ids.insert(line.id);
    }
    return true;
}

QHash<QString, QString> copyEpisodeDialogueLines(ProjectDraft* draft, const QString& sourceId, const QString& targetId,
    const QHash<QString, QString>& blockIds, const QHash<QString, QString>& sceneIds,
    const QHash<QString, QString>& versionIds, const QHash<QString, QString>& versionBlockIds,
    const QHash<QString, QString>& shotIds, QHash<QString, QString>* candidateIds)
{
    QHash<QString, QString> lineIds;
    for (const auto& line : draft->dialogueLines)
        if (line.episodeId == sourceId) lineIds.insert(line.id, QUuid::createUuid().toString(QUuid::WithoutBraces));
    QList<DialogueLineDraft> copies;
    for (auto line : draft->dialogueLines) {
        if (line.episodeId != sourceId) continue;
        line.id = lineIds.value(line.id);
        line.episodeId = targetId;
        // 版本段落身份只在所属版本内唯一，不能把另一版本的同名身份当作同一来源。
        const auto& map = line.sourceVersionId.isEmpty() ? blockIds : versionBlockIds;
        const auto key = line.sourceVersionId.isEmpty() ? line.sourceBlockId
            : line.sourceVersionId + QLatin1Char('/') + line.sourceBlockId;
        line.sourceBlockId = map.value(key, line.sourceBlockId);
        line.sourceVersionId = versionIds.value(line.sourceVersionId, line.sourceVersionId);
        line.sceneId = sceneIds.value(line.sceneId, line.sceneId);
        line.originalLineId = lineIds.value(line.originalLineId, line.originalLineId);
        for (auto& audio : line.audioCandidates) {
            const auto oldId = audio.id;
            audio.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            if (candidateIds) candidateIds->insert(oldId, audio.id);
            audio.shotId = shotIds.value(audio.shotId, audio.shotId);
            if (!audio.mediaLink.isEmpty()) audio.mediaLink.insert("reviewRequired", true);
            if (audio.status == "accepted") audio.status = QStringLiteral("candidate");
        }
        copies.append(line);
    }
    draft->dialogueLines.append(copies);
    return lineIds;
}
} // 命名空间 sceneforge::project
