#include "projectcontroller.h"

#include "scenebreakdown.h"
#include "shotdesign.h"
#include "shotdesigncandidate.h"

#include <QCryptographicHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>

#include <cmath>

#include <algorithm>

namespace sceneforge::project {
namespace {

QJsonObject creativeBriefSnapshot(const CreativeBrief& brief)
{
    return {
        {QStringLiteral("description"), brief.description},
        {QStringLiteral("storySynopsis"), brief.storySynopsis},
        {QStringLiteral("genre"), brief.genre},
        {QStringLiteral("theme"), brief.theme},
        {QStringLiteral("centralConflict"), brief.centralConflict},
        {QStringLiteral("characterRelationships"), brief.characterRelationships},
        {QStringLiteral("endingDirection"), brief.endingDirection},
        {QStringLiteral("episodeOutline"), brief.episodeOutline},
        {QStringLiteral("sceneOutline"), brief.sceneOutline},
        {QStringLiteral("targetAudience"), brief.targetAudience},
        {QStringLiteral("tone"), brief.tone},
        {QStringLiteral("targetDuration"), brief.targetDuration},
        {QStringLiteral("language"), brief.language},
        {QStringLiteral("platformDirection"), brief.platformDirection},
        {QStringLiteral("requiredElements"), brief.requiredElements},
        {QStringLiteral("forbiddenElements"), brief.forbiddenElements}
    };
}

QJsonObject sceneSnapshot(const SceneDraft& scene)
{
    return {
        {QStringLiteral("id"), scene.id},
        {QStringLiteral("sortOrder"), scene.sortOrder},
        {QStringLiteral("title"), scene.title},
        {QStringLiteral("goal"), scene.goal},
        {QStringLiteral("conflictOrTurn"), scene.conflictOrTurn},
        {QStringLiteral("targetDurationSeconds"), scene.targetDurationSeconds},
        {QStringLiteral("breakdown"), sceneBreakdownToJson(scene.breakdown)},
        {QStringLiteral("bibleItemIds"), QJsonArray::fromStringList(scene.bibleItemIds)},
        {QStringLiteral("contentStatus"), scene.contentStatus}
    };
}

QJsonObject scriptBlockSnapshot(const ScriptBlockDraft& block)
{
    return {
        {QStringLiteral("id"), block.id},
        {QStringLiteral("sceneId"), block.sceneId},
        {QStringLiteral("blockType"), block.blockType},
        {QStringLiteral("text"), block.text},
        {QStringLiteral("contentStatus"), block.contentStatus},
        {QStringLiteral("sortOrder"), block.sortOrder}
    };
}

QJsonObject shotSnapshot(const ShotDraft& shot)
{
    return {
        {QStringLiteral("id"), shot.id},
        {QStringLiteral("sceneId"), shot.sceneId},
        {QStringLiteral("sortOrder"), shot.sortOrder},
        {QStringLiteral("title"), shot.title},
        {QStringLiteral("description"), shot.description},
        {QStringLiteral("design"), shotDesignToJson(shot.design)},
        {QStringLiteral("contentStatus"), shot.contentStatus},
        {QStringLiteral("workflowStatus"), shot.workflowStatus},
        {QStringLiteral("scriptBlockIds"), QJsonArray::fromStringList(shot.scriptBlockIds)},
        {QStringLiteral("bibleItemIds"), QJsonArray::fromStringList(shot.bibleItemIds)},
        {QStringLiteral("designCandidates"), shotDesignCandidatesToJson(shot.designCandidates)}
    };
}

QJsonObject bibleItemSnapshot(const BibleItemDraft& item)
{
    return {
        {QStringLiteral("id"), item.id},
        {QStringLiteral("type"), item.itemType},
        {QStringLiteral("name"), item.name},
        {QStringLiteral("description"), item.description},
        {QStringLiteral("contentStatus"), item.contentStatus},
        {QStringLiteral("certaintyStatus"), item.certaintyStatus},
        {QStringLiteral("details"), QJsonObject::fromVariantMap(item.details)}
    };
}

} // namespace

QVariantMap ProjectController::aiStoryboardTargetSnapshot(const QString& targetType,
                                                          const QString& targetId) const
{
    const auto invalid = [](const QString& message) {
        return QVariantMap{{QStringLiteral("valid"), false},
                           {QStringLiteral("error"), message}};
    };
    if (!hasOpenProject()) {
        return invalid(QStringLiteral("请先打开作品。"));
    }
    if (targetType != QStringLiteral("episode") && targetType != QStringLiteral("scene")
        && targetType != QStringLiteral("shot")) {
        return invalid(QStringLiteral("AI 分镜目标必须是一集、一场或一个镜头。"));
    }

    const EpisodeDraft* episode = nullptr;
    const SceneDraft* targetScene = nullptr;
    const ShotDraft* targetShot = nullptr;
    for (const EpisodeDraft& candidate : m_draft.episodes) {
        if (targetType == QStringLiteral("episode") && candidate.id == targetId) {
            episode = &candidate;
            break;
        }
        if (targetType == QStringLiteral("scene")) {
            const auto found = std::find_if(candidate.scenes.cbegin(), candidate.scenes.cend(),
                [&targetId](const SceneDraft& scene) { return scene.id == targetId; });
            if (found != candidate.scenes.cend()) {
                episode = &candidate;
                targetScene = &*found;
                break;
            }
        }
        if (targetType == QStringLiteral("shot")) {
            const auto found = std::find_if(candidate.shots.cbegin(), candidate.shots.cend(),
                [&targetId](const ShotDraft& shot) { return shot.id == targetId; });
            if (found != candidate.shots.cend()) {
                episode = &candidate;
                targetShot = &*found;
                const auto linkedScene = std::find_if(candidate.scenes.cbegin(),
                    candidate.scenes.cend(), [&found](const SceneDraft& scene) {
                        return scene.id == found->sceneId;
                    });
                if (linkedScene != candidate.scenes.cend()) {
                    targetScene = &*linkedScene;
                }
                break;
            }
        }
    }
    if (episode == nullptr) {
        return invalid(QStringLiteral("所选分镜目标已失效。"));
    }

    QList<const SceneDraft*> targetScenes;
    QList<const ShotDraft*> targetShots;
    QList<const ScriptBlockDraft*> targetBlocks;
    QSet<QString> sceneIds;
    QSet<QString> referencedBibleIds;
    for (const QString& id : episode->bibleItemIds) referencedBibleIds.insert(id);

    for (const SceneDraft& scene : episode->scenes) {
        const bool included = targetType == QStringLiteral("episode")
            || (targetType == QStringLiteral("scene") && scene.id == targetId)
            || (targetType == QStringLiteral("shot") && targetShot != nullptr
                && !targetShot->sceneId.isEmpty() && scene.id == targetShot->sceneId);
        if (!included) continue;
        targetScenes.append(&scene);
        sceneIds.insert(scene.id);
        for (const QString& id : scene.bibleItemIds) referencedBibleIds.insert(id);
    }

    for (const ShotDraft& shot : episode->shots) {
        const bool included = targetType == QStringLiteral("episode")
            || (targetType == QStringLiteral("scene") && shot.sceneId == targetId)
            || (targetType == QStringLiteral("shot") && shot.id == targetId);
        if (!included) continue;
        targetShots.append(&shot);
        for (const QString& id : shot.bibleItemIds) referencedBibleIds.insert(id);
    }

    QSet<QString> sourceBlockIds;
    if (targetShot != nullptr) {
        for (const QString& id : targetShot->scriptBlockIds) sourceBlockIds.insert(id);
    }
    for (const ScriptBlockDraft& block : episode->scriptBlocks) {
        const bool included = targetType == QStringLiteral("episode")
            || (targetType == QStringLiteral("scene") && block.sceneId == targetId)
            || (targetType == QStringLiteral("shot") && sourceBlockIds.contains(block.id));
        if (included) targetBlocks.append(&block);
    }
    for (auto it = sourceBlockIds.cbegin(); it != sourceBlockIds.cend(); ++it) {
        if (std::none_of(targetBlocks.cbegin(), targetBlocks.cend(), [&it](const auto* block) {
                return block->id == *it;
            })) {
            return invalid(QStringLiteral("目标镜头关联的剧本段落已失效，请先修复关联。"));
        }
    }

    QJsonArray scenesJson;
    QJsonArray sceneIdArray;
    QStringList contextLines;
    for (const SceneDraft* scene : targetScenes) {
        scenesJson.append(sceneSnapshot(*scene));
        sceneIdArray.append(scene->id);
        const SceneBreakdown& breakdown = scene->breakdown;
        QString line = QStringLiteral("场次 %1：%2；目标：%3；冲突/转折：%4")
            .arg(scene->sortOrder + 1).arg(scene->title, scene->goal, scene->conflictOrTurn);
        if (!breakdown.location.trimmed().isEmpty())
            line += QStringLiteral("；地点：") + breakdown.location;
        if (!breakdown.timeOfDay.trimmed().isEmpty())
            line += QStringLiteral("；时间：") + breakdown.timeOfDay;
        if (!breakdown.setting.trimmed().isEmpty())
            line += QStringLiteral("；环境：") + breakdown.setting;
        if (!breakdown.characters.trimmed().isEmpty())
            line += QStringLiteral("；角色：") + breakdown.characters;
        if (!breakdown.props.trimmed().isEmpty())
            line += QStringLiteral("；道具：") + breakdown.props;
        if (!breakdown.actionSummary.trimmed().isEmpty())
            line += QStringLiteral("；动作摘要：") + breakdown.actionSummary;
        if (!breakdown.emotionalGoal.trimmed().isEmpty())
            line += QStringLiteral("；情绪目标：") + breakdown.emotionalGoal;
        if (!breakdown.visualToneException.trimmed().isEmpty())
            line += QStringLiteral("；本场视觉基调例外：") + breakdown.visualToneException;
        contextLines.append(line);
    }

    QJsonArray blocksJson;
    QJsonArray blockIdArray;
    for (const ScriptBlockDraft* block : targetBlocks) {
        blocksJson.append(scriptBlockSnapshot(*block));
        blockIdArray.append(block->id);
    }

    QJsonArray shotsJson;
    QJsonArray shotIdArray;
    for (const ShotDraft* shot : targetShots) {
        shotsJson.append(shotSnapshot(*shot));
        shotIdArray.append(shot->id);
        contextLines.append(QStringLiteral("现有镜头 %1：%2；画面：%3；动作：%4；制作进度：%5")
            .arg(shot->sortOrder + 1).arg(shot->title, shot->description,
                 shot->design.action, shot->workflowStatus));
    }

    QJsonArray bibleJson;
    for (const BibleItemDraft& item : m_draft.bibleItems) {
        if (referencedBibleIds.contains(item.id)) bibleJson.append(bibleItemSnapshot(item));
    }
    QJsonObject baseline{
        {QStringLiteral("projectId"), currentProjectId()},
        {QStringLiteral("targetType"), targetType},
        {QStringLiteral("targetId"), targetId},
        {QStringLiteral("episodeId"), episode->id},
        {QStringLiteral("episodeTitle"), episode->title},
        {QStringLiteral("projectBrief"), creativeBriefSnapshot(m_draft.brief)},
        {QStringLiteral("episodeBrief"), creativeBriefSnapshot(episode->brief)},
        {QStringLiteral("scenes"), scenesJson},
        {QStringLiteral("scriptBlocks"), blocksJson},
        {QStringLiteral("shots"), shotsJson},
        {QStringLiteral("bibleItems"), bibleJson}
    };
    const QByteArray baselineJson = QJsonDocument(baseline).toJson(QJsonDocument::Compact);
    const QString fingerprint = QString::fromLatin1(QCryptographicHash::hash(
        baselineJson, QCryptographicHash::Sha256).toHex());
    const QString title = targetType == QStringLiteral("episode") ? episode->title
        : targetType == QStringLiteral("scene") ? targetScene->title : targetShot->title;

    return {
        {QStringLiteral("valid"), true},
        {QStringLiteral("targetTitle"), title},
        {QStringLiteral("episodeId"), episode->id},
        {QStringLiteral("sceneId"), targetScene != nullptr ? targetScene->id : QString()},
        {QStringLiteral("sceneIds"), sceneIdArray.toVariantList()},
        {QStringLiteral("sourceBlockIds"), blockIdArray.toVariantList()},
        {QStringLiteral("existingShotIds"), shotIdArray.toVariantList()},
        {QStringLiteral("targetSnapshotSha256"), fingerprint},
        {QStringLiteral("targetSnapshotJson"), QString::fromUtf8(baselineJson)},
        {QStringLiteral("contextText"), contextLines.join(QLatin1Char('\n'))}
    };
}

QVariantList ProjectController::aiStoryboardTargetOptions() const
{
    QVariantList result;
    if (!hasOpenProject()) return result;
    for (const EpisodeDraft& episode : m_draft.episodes) {
        result.append(QVariantMap{
            {QStringLiteral("type"), QStringLiteral("episode")},
            {QStringLiteral("id"), episode.id},
            {QStringLiteral("label"), QStringLiteral("整集分镜：") + episode.title}
        });
        for (const SceneDraft& scene : episode.scenes) {
            result.append(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("scene")},
                {QStringLiteral("id"), scene.id},
                {QStringLiteral("label"), QStringLiteral("场次分镜：") + episode.title
                    + QStringLiteral(" · ") + scene.title}
            });
        }
        for (const ShotDraft& shot : episode.shots) {
            result.append(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("shot")},
                {QStringLiteral("id"), shot.id},
                {QStringLiteral("label"), QStringLiteral("重写镜头：") + episode.title
                    + QStringLiteral(" · ") + shot.title}
            });
        }
    }
    return result;
}

bool ProjectController::acceptAiStoryboardCandidates(const QString& taskId,
                                                     const QString& candidatesJson)
{
    if (!ensureNoPackageTask()) return false;
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (task == nullptr || task->operation != QStringLiteral("storyboard_generate")
        || task->status != QStringLiteral("succeeded")) {
        setError(QStringLiteral("只有已完成且待逐镜头审核的分镜候选可以采纳。"));
        return false;
    }

    const QJsonDocument document = QJsonDocument::fromJson(candidatesJson.toUtf8());
    if (!document.isObject()) {
        setError(QStringLiteral("分镜候选不是有效 JSON 对象，正式分镜未改变。"));
        return false;
    }
    const QJsonObject root = document.object();
    const QJsonArray candidates = root.value(QStringLiteral("shots")).toArray();
    if (root.value(QStringLiteral("format")).toString()
            != QStringLiteral("sceneforge.storyboard-candidates.v1")
        || candidates.isEmpty() || candidates.size() > 50) {
        setError(QStringLiteral("分镜候选结构无效或数量超出 1–50 个，正式分镜未改变。"));
        return false;
    }

    const QJsonObject taskManifest = QJsonDocument::fromJson(
        task->contextManifestJson.toUtf8()).object();
    const QString targetType = task->targetType;
    const QString targetId = task->targetId;
    const QVariantMap currentTarget = aiStoryboardTargetSnapshot(targetType, targetId);
    if (!currentTarget.value(QStringLiteral("valid")).toBool()
        || taskManifest.value(QStringLiteral("storyboardTargetSnapshotSha256")).toString().isEmpty()
        || currentTarget.value(QStringLiteral("targetSnapshotSha256")).toString()
               != taskManifest.value(QStringLiteral("storyboardTargetSnapshotSha256")).toString()
        || taskManifest.value(QStringLiteral("storyboardEpisodeId")).toString()
               != currentTarget.value(QStringLiteral("episodeId")).toString()) {
        setError(QStringLiteral("生成后场次、剧本、设定或镜头已变化；为避免覆盖新内容，本次候选不能采纳，请重新生成。"));
        return false;
    }

    const QString episodeId = currentTarget.value(QStringLiteral("episodeId")).toString();
    auto episode = std::find_if(m_draft.episodes.begin(), m_draft.episodes.end(),
        [&episodeId](const EpisodeDraft& item) { return item.id == episodeId; });
    if (episode == m_draft.episodes.end()) {
        setError(QStringLiteral("分镜目标剧集已不存在，正式分镜未改变。"));
        return false;
    }

    QSet<QString> allowedSceneIds;
    for (const QJsonValue& value : taskManifest.value(
             QStringLiteral("storyboardSceneIds")).toArray()) {
        if (value.isString()) allowedSceneIds.insert(value.toString());
    }
    QSet<QString> allowedBlockIds;
    for (const QJsonValue& value : taskManifest.value(
             QStringLiteral("storyboardSourceBlockIds")).toArray()) {
        if (value.isString()) allowedBlockIds.insert(value.toString());
    }

    struct AcceptedShot final {
        QString sceneId;
        QString targetShotId;
        QString title;
        QString description;
        ShotDesign design;
        QStringList sourceBlockIds;
        bool selected = false;
    };
    QList<AcceptedShot> validated;
    QSet<QString> referencedTargetShots;
    int selectedCount = 0;
    for (const QJsonValue& value : candidates) {
        if (!value.isObject()) {
            setError(QStringLiteral("某条分镜候选格式无效，正式分镜未改变。"));
            return false;
        }
        const QJsonObject item = value.toObject();
        static const QSet<QString> allowedKeys{
            QStringLiteral("sceneId"), QStringLiteral("targetShotId"),
            QStringLiteral("title"), QStringLiteral("description"),
            QStringLiteral("design"), QStringLiteral("sourceBlockIds"),
            QStringLiteral("selected")};
        for (auto it = item.begin(); it != item.end(); ++it) {
            if (!allowedKeys.contains(it.key())) {
                setError(QStringLiteral("分镜候选包含不支持的字段；正式分镜未改变。"));
                return false;
            }
        }
        if (!item.value(QStringLiteral("sceneId")).isString()
            || !item.value(QStringLiteral("targetShotId")).isString()
            || !item.value(QStringLiteral("title")).isString()
            || !item.value(QStringLiteral("description")).isString()
            || !item.value(QStringLiteral("design")).isObject()
            || !item.value(QStringLiteral("sourceBlockIds")).isArray()
            || !item.value(QStringLiteral("selected")).isBool()) {
            setError(QStringLiteral("分镜候选字段格式无效，正式分镜未改变。"));
            return false;
        }
        AcceptedShot shot;
        shot.sceneId = item.value(QStringLiteral("sceneId")).toString();
        shot.targetShotId = item.value(QStringLiteral("targetShotId")).toString();
        shot.title = item.value(QStringLiteral("title")).toString().trimmed();
        shot.description = item.value(QStringLiteral("description")).toString();
        shot.selected = item.value(QStringLiteral("selected")).toBool();
        QString designError;
        if (shot.title.isEmpty() || shot.title.size() > 120 || shot.description.size() > 65536
            || !readShotDesign(item.value(QStringLiteral("design")).toObject(),
                               &shot.design, &designError)) {
            setError(designError.isEmpty()
                ? QStringLiteral("分镜候选标题或画面描述为空或过长，正式分镜未改变。")
                : designError + QStringLiteral("正式分镜未改变。"));
            return false;
        }
        QSet<QString> uniqueSources;
        for (const QJsonValue& source : item.value(QStringLiteral("sourceBlockIds")).toArray()) {
            if (!source.isString() || source.toString().isEmpty()
                || !allowedBlockIds.contains(source.toString())
                || uniqueSources.contains(source.toString())) {
                setError(QStringLiteral("分镜候选引用了不存在或重复的剧本来源，正式分镜未改变。"));
                return false;
            }
            uniqueSources.insert(source.toString());
            shot.sourceBlockIds.append(source.toString());
        }
        if (targetType == QStringLiteral("shot")) {
            if (shot.targetShotId != targetId || referencedTargetShots.contains(targetId)
                || shot.sceneId != currentTarget.value(QStringLiteral("sceneId")).toString()) {
                setError(QStringLiteral("镜头重写候选指向了错误的目标，正式分镜未改变。"));
                return false;
            }
            referencedTargetShots.insert(targetId);
        } else {
            if (!shot.targetShotId.isEmpty()
                || (!shot.sceneId.isEmpty() && !allowedSceneIds.contains(shot.sceneId))
                || (targetType == QStringLiteral("scene")
                    && shot.sceneId != task->targetId)
                || (targetType == QStringLiteral("episode") && allowedSceneIds.isEmpty()
                    && !shot.sceneId.isEmpty())) {
                setError(QStringLiteral("新镜头候选指向了目标范围外的场次，正式分镜未改变。"));
                return false;
            }
        }
        if (shot.selected) ++selectedCount;
        validated.append(shot);
    }
    if (targetType == QStringLiteral("shot") && validated.size() != 1) {
        setError(QStringLiteral("单镜头重写必须恰好返回一个候选，正式分镜未改变。"));
        return false;
    }
    if (selectedCount == 0) {
        setError(QStringLiteral("请先逐镜头勾选至少一个要采纳的候选。"));
        return false;
    }

    const ProjectDraft previous = m_draft;
    for (const AcceptedShot& candidate : validated) {
        if (!candidate.selected) continue;
        if (targetType == QStringLiteral("shot")) {
            auto existing = std::find_if(episode->shots.begin(), episode->shots.end(),
                [&candidate](const ShotDraft& shot) { return shot.id == candidate.targetShotId; });
            if (existing == episode->shots.end() || existing->designCandidates.size() >= 50) {
                m_draft = previous;
                setError(QStringLiteral("目标镜头不存在或候选数量已达上限，正式分镜未改变。"));
                return false;
            }
            // AI 分镜重写不得隐式抹去用户记录的视觉基调偏离及其理由。
            ShotDesign chosenDesign = candidate.design;
            chosenDesign.visualToneDeviation = existing->design.visualToneDeviation;
            chosenDesign.visualToneDeviationReason = existing->design.visualToneDeviationReason;
            const bool hasAdoptedDesign = std::any_of(
                existing->designCandidates.cbegin(), existing->designCandidates.cend(),
                [](const ShotDesignCandidateDraft& value) {
                    return value.status == QStringLiteral("accepted");
                });
            const bool hasCurrentDesign = existing->design != ShotDesign{}
                                          || !existing->description.trimmed().isEmpty()
                                          || existing->title != QStringLiteral("新建镜头");
            if (!hasAdoptedDesign && hasCurrentDesign) {
                ShotDesignCandidateDraft previousDesign;
                previousDesign.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
                previousDesign.title = (QStringLiteral("采纳前：") + existing->title).left(120);
                previousDesign.description = existing->description;
                previousDesign.design = existing->design;
                previousDesign.status = QStringLiteral("candidate");
                previousDesign.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
                existing->designCandidates.append(previousDesign);
            }
            for (ShotDesignCandidateDraft& previousCandidate : existing->designCandidates) {
                if (previousCandidate.status == QStringLiteral("accepted"))
                    previousCandidate.status = QStringLiteral("candidate");
            }
            ShotDesignCandidateDraft designCandidate;
            designCandidate.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            designCandidate.title = candidate.title;
            designCandidate.description = candidate.description;
            designCandidate.design = chosenDesign;
            designCandidate.status = QStringLiteral("accepted");
            designCandidate.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            existing->designCandidates.append(designCandidate);
            existing->title = candidate.title;
            existing->description = candidate.description;
            existing->design = chosenDesign;
            existing->contentStatus = QStringLiteral("suggestion");
            existing->workflowStatus = QStringLiteral("to_review");
        } else {
            ShotDraft created;
            created.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            created.sceneId = candidate.sceneId;
            created.title = candidate.title;
            created.description = candidate.description;
            created.design = candidate.design;
            created.contentStatus = QStringLiteral("suggestion");
            created.workflowStatus = QStringLiteral("to_review");
            created.scriptBlockIds = candidate.sourceBlockIds;
            ShotDesignCandidateDraft designCandidate;
            designCandidate.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            designCandidate.title = candidate.title;
            designCandidate.description = candidate.description;
            designCandidate.design = candidate.design;
            designCandidate.status = QStringLiteral("accepted");
            designCandidate.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
            created.designCandidates.append(designCandidate);
            qsizetype insertionIndex = episode->shots.size();
            if (targetType == QStringLiteral("scene")) {
                for (qsizetype index = 0; index < episode->shots.size(); ++index) {
                    if (episode->shots.at(index).sceneId == candidate.sceneId)
                        insertionIndex = index + 1;
                }
            }
            created.sortOrder = static_cast<int>(insertionIndex);
            episode->shots.insert(insertionIndex, created);
            for (qsizetype index = 0; index < episode->shots.size(); ++index)
                episode->shots[index].sortOrder = static_cast<int>(index);
        }
    }
    invalidateConfirmation(&*episode);
    task = findAiTask(taskId);
    task->candidateText = candidatesJson;
    task->status = QStringLiteral("accepted");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately()) {
        m_draft = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

} // namespace sceneforge::project
