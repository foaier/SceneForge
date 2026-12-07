#include "projectcontroller.h"

#include <QJsonObject>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
void captureSource(DialogueLineDraft* line, const QVariantMap& source)
{
    line->sourceText = source.value("text").toString();
    line->sourceLanguage = source.value("language").toString();
    line->sourceBlockType = source.value("blockType").toString();
    line->sceneId = source.value("sceneId").toString();
}
} // 匿名命名空间

bool ProjectController::removeDialogueLine(const QVariantMap& baseline)
{
    if (!ensureNoPackageTask()) return false;
    const auto id = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueLineSnapshot(id);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白或作品已变化，请重新打开后再移除。"));
        return false;
    }
    for (const auto& line : m_draft.dialogueLines)
        if (line.originalLineId == id) {
            setError(QStringLiteral("该原句仍有译文，请先移除关联译文，再移除原句。"));
            return false;
        }
    auto candidate = m_draft;
    candidate.dialogueLines.removeIf([&](const auto& line) { return line.id == id; });
    QString error;
    if (!m_repository.saveDraft(candidate, &error)) { setError(error); return false; }
    m_draft = std::move(candidate);
    ++m_structureRevision;
    markSaved();
    emit draftChanged();
    refreshHistory();
    refreshStoryImpacts();
    setOperationMessage(QStringLiteral("对白已移除，原剧本保持不变。"));
    return true;
}

QVariantList ProjectController::dialogueLines() const
{
    QVariantList result;
    for (const auto& line : m_draft.dialogueLines)
        if (line.episodeId == currentEpisodeId()) result.append(dialogueLineView(m_draft, line));
    return result;
}

QVariantList ProjectController::dialogueSourceChoices() const
{
    QVariantList result;
    const auto* episode = selectedEpisode();
    if (!episode) return result;
    const auto append = [&](const auto& blocks, const QString& versionId, const QString& label) {
        for (const auto& block : blocks) {
            if (block.text.trimmed().isEmpty()) continue;
            result.append(QVariantMap{{"blockId", block.id}, {"versionId", versionId},
                {"label", label + QStringLiteral(" · ") + block.text.simplified().left(70)}});
        }
    };
    append(episode->scriptBlocks, {}, QStringLiteral("当前剧本"));
    for (const auto& version : episode->scriptVersions)
        append(version.blocks, version.id, version.language + QStringLiteral("版本 · ") + version.id.left(8));
    return result;
}

QVariantMap ProjectController::newDialogueSnapshot(const QString& blockId, const QString& versionId, const QString& originalId) const
{
    const auto* episode = selectedEpisode();
    if (!episode) return {};
    DialogueLineDraft line;
    line.episodeId = episode->id;
    line.language = episode->brief.language;
    line.sourceBlockId = blockId;
    line.sourceVersionId = versionId;
    if (!originalId.isEmpty()) {
        const auto* original = findDialogueLine(m_draft, originalId);
        if (!original || original->episodeId != episode->id || !original->originalLineId.isEmpty()
            || !blockId.isEmpty() || !versionId.isEmpty()) return {};
        line = *original;
        line.id.clear();
        line.originalLineId = originalId;
        line.originalText = original->text;
        line.text.clear();
        line.language.clear();
        // 译文表达要求需逐语言制定，不自动复制发音和强调规则。
        line.delivery.clear();
        line.audioCandidates.clear();
        line.speechPlan.clear();
    } else if (!blockId.isEmpty()) {
        const auto source = dialogueSource(m_draft, line);
        if (source.isEmpty()) return {};
        captureSource(&line, source);
        line.text = line.sourceText;
        line.language = line.sourceLanguage;
    } else if (!versionId.isEmpty()) return {};
    return {{"projectId", currentProjectId()}, {"episodeId", episode->id}, {"line", dialogueLineView(m_draft, line)}};
}

QVariantMap ProjectController::dialogueLineSnapshot(const QString& lineId) const
{
    const auto* line = findDialogueLine(m_draft, lineId);
    if (!hasOpenProject() || !line || line->episodeId != currentEpisodeId()) return {};
    return {{"projectId", currentProjectId()}, {"episodeId", currentEpisodeId()}, {"line", dialogueLineView(m_draft, *line)}};
}

bool ProjectController::saveDialogueLine(const QVariantMap& baseline, const QVariantMap& values, bool acknowledgeSource)
{
    if (!ensureNoPackageTask()) return false;
    const auto previous = baseline.value("line").toMap();
    const auto id = previous.value("id").toString();
    const auto originalId = previous.value("originalLineId").toString();
    const auto current = id.isEmpty()
        ? newDialogueSnapshot(originalId.isEmpty() ? previous.value("sourceBlockId").toString() : QString{},
                              originalId.isEmpty() ? previous.value("sourceVersionId").toString() : QString{}, originalId)
        : dialogueLineSnapshot(id);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("作品、对白、来源或声音设定已变化，请重新打开编辑窗口；未保存文字仍保留在窗口中。"));
        return false;
    }
    for (auto it = values.cbegin(); it != values.cend(); ++it) {
        if (!QStringList{"text", "language", "speakerKind", "characterId", "delivery"}.contains(it.key())
            || (it.key() == "delivery" ? it.value().metaType().id() != QMetaType::QVariantMap
                                      : it.value().metaType().id() != QMetaType::QString)) {
            setError(QStringLiteral("对白编辑字段无效，原内容已保留。"));
            return false;
        }
    }
    DialogueLineDraft line;
    auto persisted = previous;
    for (const auto& key : {"currentSource", "sourceStatus", "currentOriginalText", "translationStale", "characterMissing", "characterName", "voiceSettings"}) persisted.remove(key);
    QString error;
    if (!decodeDialogueLine(persisted, &line, &error)) { setError(error); return false; }
    line.text = values.value("text").toString();
    line.language = values.value("language").toString().trimmed();
    line.speakerKind = values.value("speakerKind").toString();
    line.characterId = values.value("characterId").toString();
    line.delivery = values.value("delivery").toMap();
    if (line.speakerKind == "character" && line.characterId != previous.value("characterId").toString()
        && std::none_of(m_draft.bibleItems.cbegin(), m_draft.bibleItems.cend(), [&](const auto& item) {
            return item.id == line.characterId && item.itemType == "character";
        })) {
        setError(QStringLiteral("请选择仍存在的角色，不能把对白关联到未知角色。"));
        return false;
    }
    if (acknowledgeSource) {
        const auto source = dialogueSource(m_draft, line);
        if (!line.sourceBlockId.isEmpty() && source.isEmpty()) {
            setError(QStringLiteral("原剧本来源已不存在，无法确认该来源；对白与旧来源快照保持可用。"));
            return false;
        }
        if (!source.isEmpty()) captureSource(&line, source);
        if (const auto* original = findDialogueLine(m_draft, line.originalLineId)) line.originalText = original->text;
    }
    auto candidate = m_draft;
    if (id.isEmpty()) {
        line.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        candidate.dialogueLines.append(line);
    } else {
        for (auto& item : candidate.dialogueLines) if (item.id == id) item = line;
    }
    if (!m_repository.saveDraft(candidate, &error)) { setError(error); return false; }
    m_draft = std::move(candidate);
    ++m_structureRevision;
    markSaved();
    emit draftChanged();
    refreshHistory();
    refreshStoryImpacts();
    setOperationMessage(QStringLiteral("对白已保存，原剧本和其他语言台词保持独立。"));
    return true;
}
} // 命名空间 sceneforge::project
