#include "projectcontroller.h"

#include <QJsonObject>
#include <QTextBoundaryFinder>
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
        line.translationStatus = QStringLiteral("candidate");
        line.translationSettings = {{"purpose", "natural"}, {"characterLimit", 80}, {"targetDurationMilliseconds", 0}};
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

QVariantMap ProjectController::dialogueTranslationFit(const QVariantMap& baseline, const QString& text,
                                                     const QVariantMap& settings) const
{
    QString error;
    if (!hasOpenProject() || baseline.value("projectId").toString() != currentProjectId()
        || baseline.value("episodeId").toString() != currentEpisodeId()
        || settings.isEmpty() || !validateTranslationSettings(settings, &error))
        return {{"valid", false}, {"message", error.isEmpty() ? QStringLiteral("请重新打开译文后检查。") : error}};
    const auto line = baseline.value("line").toMap();
    const auto* original = findDialogueLine(m_draft, line.value("originalLineId").toString());
    if (!original || original->episodeId != currentEpisodeId())
        return {{"valid", false}, {"message", QStringLiteral("原句已不存在，无法对照译文时长。")}};

    const int limit = settings.value("characterLimit").toInt();
    int count = 0, overflow = -1;
    QTextBoundaryFinder boundaries(QTextBoundaryFinder::Grapheme, text);
    int start = 0;
    for (int end = boundaries.toNextBoundary(); end >= 0; end = boundaries.toNextBoundary()) {
        if (count == limit && overflow < 0) overflow = start;
        ++count;
        start = end;
    }
    const auto acceptedDuration = [](const DialogueLineDraft* dialogue) -> qint64 {
        if (!dialogue) return 0;
        for (const auto& audio : dialogue->audioCandidates)
            if (audio.status == QStringLiteral("accepted") && audio.format.sampleRate > 0)
                return (audio.endFrame - audio.firstFrame) * 1000 / audio.format.sampleRate;
        return 0;
    };
    const auto requested = settings.value("targetDurationMilliseconds").toLongLong();
    const auto reference = requested > 0 ? requested : acceptedDuration(original);
    const auto* current = findDialogueLine(m_draft, line.value("id").toString());
    const auto recorded = acceptedDuration(current);
    // 阅读提示仅提供可调整线索，不能替代实际录音、语气和自然阅读复核。
    const qint64 estimated = qint64(count) * 50;
    const bool textChanged = current && current->text != text;
    bool recordingNeedsReview = textChanged;
    if (current) for (const auto& audio : current->audioCandidates)
        if (audio.status == QStringLiteral("accepted")
            && QJsonObject::fromVariantMap(audio.inputSnapshot) != QJsonObject::fromVariantMap(dialogueAudioInput(m_draft, *current)))
            recordingNeedsReview = true;
    const bool recordingOver = recorded > 0 && reference > 0 && recorded > reference;
    const bool readingOver = reference > 0 && estimated > reference;
    QStringList messages{QStringLiteral("%1 个字符，上限 %2。阅读参考按每秒 20 字符估算，不能代表配音时长。").arg(count).arg(limit)};
    if (overflow >= 0) messages.append(QStringLiteral("从第 %1 个字符起超出上限，可修改译文或拆分字幕，不会自动删字。").arg(limit + 1));
    if (reference > 0) {
        messages.append(QStringLiteral("%1：%2 秒；阅读参考：%3 秒。")
            .arg(requested > 0 ? QStringLiteral("指定目标") : QStringLiteral("原句已采用录音片段"))
            .arg(reference / 1000.0, 0, 'f', 2).arg(estimated / 1000.0, 0, 'f', 2));
        if (readingOver) messages.append(QStringLiteral("文字阅读参考超出目标，可调整措辞、字幕分段或目标时长；需人工复核。"));
    } else messages.append(QStringLiteral("尚无目标时长或原句已采用录音，可填写目标时长后对照。"));
    if (recorded > 0) {
        messages.append(QStringLiteral("译文已采用录音片段：%1 秒。%2")
            .arg(recorded / 1000.0, 0, 'f', 2)
            .arg(recordingOver ? QStringLiteral("超出目标，可调整台词、语速或重新录音。") : QString{}));
        if (textChanged) messages.append(QStringLiteral("当前文字尚未保存，已有录音对应旧稿，保存后需重新检查或录制。"));
        else if (recordingNeedsReview) messages.append(QStringLiteral("已有录音的台词、来源或声音设定依据已变化，请重新复核或录制。"));
    } else messages.append(QStringLiteral("译文尚无已采用录音，实际配音时长未知。"));
    return {{"valid", true}, {"characterCount", count}, {"overflowUtf16Index", overflow},
        {"estimatedReadingMilliseconds", estimated}, {"referenceMilliseconds", reference},
        {"recordedMilliseconds", recorded}, {"readingOverTarget", readingOver},
        {"recordingOverTarget", recordingOver}, {"recordingNeedsReview", recordingNeedsReview},
        {"message", messages.join('\n')}};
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
        if (!QStringList{"text", "language", "speakerKind", "characterId", "delivery", "translationSettings"}.contains(it.key())
            || ((it.key() == "delivery" || it.key() == "translationSettings") ? it.value().metaType().id() != QMetaType::QVariantMap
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
    if (!line.originalLineId.isEmpty() && (line.text != previous.value("text").toString()
        || line.language != previous.value("language").toString() || acknowledgeSource))
        line.translationStatus = QStringLiteral("candidate");
    line.speakerKind = values.value("speakerKind").toString();
    line.characterId = values.value("characterId").toString();
    line.delivery = values.value("delivery").toMap();
    if (values.contains("translationSettings")) {
        if (line.originalLineId.isEmpty() || !validateTranslationSettings(values.value("translationSettings").toMap(), &error)) {
            setError(error.isEmpty() ? QStringLiteral("请只为译文设置翻译目的。") : error);
            return false;
        }
        if (line.translationSettings != values.value("translationSettings").toMap())
            line.translationStatus = QStringLiteral("candidate");
        line.translationSettings = values.value("translationSettings").toMap();
    }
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
        for (auto& item : candidate.dialogueLines) {
            if (item.id == id) item = line;
            else if (originalId.isEmpty() && line.text != previous.value("text").toString()
                && item.originalLineId == id && item.translationStatus == QStringLiteral("accepted"))
                item.translationStatus = QStringLiteral("candidate");
        }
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

bool ProjectController::setDialogueTranslationStatus(const QVariantMap& baseline, const QString& status)
{
    if (!ensureNoPackageTask()) return false;
    if (status != QStringLiteral("accepted") && status != QStringLiteral("rejected")) {
        setError(QStringLiteral("译文候选只能接受或拒绝。"));
        return false;
    }
    const auto lineId = baseline.value("line").toMap().value("id").toString();
    const auto current = dialogueLineSnapshot(lineId);
    if (current.isEmpty() || QJsonObject::fromVariantMap(current) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("对白或作品已变化，请重新打开候选后再操作。"));
        return false;
    }
    const auto view = current.value("line").toMap();
    if (view.value("originalLineId").toString().isEmpty()) {
        setError(QStringLiteral("原始对白没有译文候选状态。"));
        return false;
    }
    if (status == QStringLiteral("accepted") && view.value("translationStale").toBool()) {
        setError(QStringLiteral("原句已变化；请先对照原句编辑并保存候选，再接受译文。"));
        return false;
    }
    auto candidate = m_draft;
    const auto originalId = view.value("originalLineId").toString();
    const auto language = view.value("language").toString();
    for (auto& line : candidate.dialogueLines) {
        if (line.id == lineId) line.translationStatus = status;
        else if (status == QStringLiteral("accepted") && line.originalLineId == originalId
            && line.language.compare(language, Qt::CaseInsensitive) == 0
            && line.translationStatus == QStringLiteral("accepted"))
            line.translationStatus = QStringLiteral("candidate");
    }
    QString error;
    if (!m_repository.saveDraft(candidate, &error)) { setError(error); return false; }
    m_draft = std::move(candidate);
    ++m_structureRevision;
    markSaved();
    emit draftChanged();
    refreshHistory();
    refreshStoryImpacts();
    setOperationMessage(status == QStringLiteral("accepted")
        ? QStringLiteral("译文候选已接受；同语言的其他已接受候选已退回待复核。")
        : QStringLiteral("译文候选已拒绝，原文和候选记录仍保留。"));
    return true;
}
} // 命名空间 sceneforge::project
