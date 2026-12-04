#include "projectcontroller.h"
#include "shotworkflow.h"
#include "shotmediaasset.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>
#include <algorithm>
#include <utility>

namespace sceneforge::project {
namespace {

bool readStringArray(const QJsonValue& value, QStringList* output)
{
    if (!value.isArray()) return false;
    QStringList result;
    for (const auto& item : value.toArray()) {
        if (!item.isString()) return false;
        result.append(item.toString());
    }
    if (output) *output = result;
    return true;
}

bool readStoryboardShot(const QJsonObject& object, ShotDraft* shot, QString* error)
{
    static const QSet<QString> keys{
        QStringLiteral("id"), QStringLiteral("sceneId"), QStringLiteral("sortOrder"),
        QStringLiteral("title"), QStringLiteral("description"), QStringLiteral("design"),
        QStringLiteral("contentStatus"), QStringLiteral("workflowStatus"),
        QStringLiteral("scriptBlockIds"), QStringLiteral("bibleItemIds"),
        QStringLiteral("designCandidates"), QStringLiteral("mediaAssets")};
    for (auto it = object.begin(); it != object.end(); ++it) {
        if (!keys.contains(it.key())) {
            if (error) *error = QStringLiteral("分镜路线版本包含无法识别的镜头字段。");
            return false;
        }
    }
    if (!object.value(QStringLiteral("id")).isString()
        || !object.value(QStringLiteral("sceneId")).isString()
        || !object.value(QStringLiteral("sortOrder")).isDouble()
        || !object.value(QStringLiteral("title")).isString()
        || !object.value(QStringLiteral("description")).isString()
        || !object.value(QStringLiteral("design")).isObject()
        || !object.value(QStringLiteral("contentStatus")).isString()
        || !object.value(QStringLiteral("workflowStatus")).isString()
        || !object.value(QStringLiteral("scriptBlockIds")).isArray()
        || !object.value(QStringLiteral("bibleItemIds")).isArray()
        || !object.value(QStringLiteral("designCandidates")).isArray()
        || (object.contains(QStringLiteral("mediaAssets"))
            && !object.value(QStringLiteral("mediaAssets")).isArray())) {
        if (error) *error = QStringLiteral("分镜路线版本中的镜头字段格式无效。");
        return false;
    }
    ShotDraft result;
    result.id = object.value(QStringLiteral("id")).toString();
    result.sceneId = object.value(QStringLiteral("sceneId")).toString();
    result.sortOrder = object.value(QStringLiteral("sortOrder")).toInt(-1);
    result.title = object.value(QStringLiteral("title")).toString();
    result.description = object.value(QStringLiteral("description")).toString();
    result.contentStatus = object.value(QStringLiteral("contentStatus")).toString();
    result.workflowStatus = object.value(QStringLiteral("workflowStatus")).toString();
    QString designError;
    if (!readShotDesign(object.value(QStringLiteral("design")).toObject(), &result.design, &designError)
        || !readStringArray(object.value(QStringLiteral("scriptBlockIds")), &result.scriptBlockIds)
        || !readStringArray(object.value(QStringLiteral("bibleItemIds")), &result.bibleItemIds)
        || !readShotDesignCandidates(object.value(QStringLiteral("designCandidates")).toArray(),
                                     &result.designCandidates, &designError)
        || QUuid::fromString(result.id).isNull() || result.sortOrder < 0
        || result.title.trimmed().isEmpty() || !isShotWorkflowStatus(result.workflowStatus)
        || (result.contentStatus != QStringLiteral("draft")
            && result.contentStatus != QStringLiteral("confirmed")
            && result.contentStatus != QStringLiteral("suggestion"))) {
        if (error) *error = designError.isEmpty()
            ? QStringLiteral("分镜路线版本中的镜头身份、顺序或状态无效。") : designError;
        return false;
    }
    QSet<QString> linkedMediaIds;
    QSet<int> mediaPositions;
    for (const QJsonValue& value : object.value(QStringLiteral("mediaAssets")).toArray()) {
        if (!value.isObject()) {
            if (error) *error = QStringLiteral("分镜路线版本的媒体关联格式无效。");
            return false;
        }
        const QJsonObject linkObject = value.toObject();
        static const QSet<QString> linkKeys{
            QStringLiteral("assetId"), QStringLiteral("usage"), QStringLiteral("sortOrder")};
        for (auto it = linkObject.begin(); it != linkObject.end(); ++it) {
            if (!linkKeys.contains(it.key())) {
                if (error) *error = QStringLiteral("分镜路线版本的媒体关联包含无法识别的字段。");
                return false;
            }
        }
        ShotMediaLinkDraft link{
            linkObject.value(QStringLiteral("assetId")).toString(),
            linkObject.value(QStringLiteral("usage")).toString(),
            linkObject.value(QStringLiteral("sortOrder")).toInt(-1)};
        if (!linkObject.value(QStringLiteral("assetId")).isString()
            || !linkObject.value(QStringLiteral("usage")).isString()
            || !linkObject.value(QStringLiteral("sortOrder")).isDouble()
            || QUuid::fromString(link.assetId).isNull()
            || !isShotMediaUsage(QStringLiteral("video"), link.usage)
                && !isShotMediaUsage(QStringLiteral("audio"), link.usage)
                && !isShotMediaUsage(QStringLiteral("subtitle"), link.usage)
            || linkedMediaIds.contains(link.assetId) || link.sortOrder < 0
            || mediaPositions.contains(link.sortOrder)) {
            if (error) *error = QStringLiteral("分镜路线版本的媒体关联身份、用途或顺序无效。");
            return false;
        }
        linkedMediaIds.insert(link.assetId);
        mediaPositions.insert(link.sortOrder);
        result.mediaAssets.append(link);
    }
    if (shot) *shot = result;
    return true;
}

bool readStoryboardVersion(const QJsonObject& snapshot,
                           QList<ShotDraft>* shots,
                           QHash<QString, QStringList>* referenceLinks,
                           QString* error)
{
    static const QSet<QString> versionKeys{
        QStringLiteral("format"), QStringLiteral("episodeId"),
        QStringLiteral("shots"), QStringLiteral("visualReferenceLinks")};
    for (auto it = snapshot.begin(); it != snapshot.end(); ++it) {
        if (!versionKeys.contains(it.key())) {
            if (error) *error = QStringLiteral("分镜路线版本包含无法识别的顶层字段。");
            return false;
        }
    }
    if (snapshot.value(QStringLiteral("format")).toString()
            != QStringLiteral("sceneforge.storyboard-version.v1")
        || !snapshot.value(QStringLiteral("episodeId")).isString()
        || QUuid::fromString(snapshot.value(QStringLiteral("episodeId")).toString()).isNull()
        || !snapshot.value(QStringLiteral("shots")).isArray()
        || !snapshot.value(QStringLiteral("visualReferenceLinks")).isArray()) {
        if (error) *error = QStringLiteral("分镜路线版本格式或所属集无效。");
        return false;
    }
    QList<ShotDraft> parsedShots;
    QSet<QString> shotIds;
    QSet<QString> candidateIds;
    QSet<int> shotPositions;
    for (const auto& value : snapshot.value(QStringLiteral("shots")).toArray()) {
        ShotDraft shot;
        if (!value.isObject() || !readStoryboardShot(value.toObject(), &shot, error)
            || shotIds.contains(shot.id) || shotPositions.contains(shot.sortOrder)) {
            if (error && error->isEmpty()) *error = QStringLiteral("分镜路线版本包含重复镜头。");
            return false;
        }
        shotIds.insert(shot.id);
        shotPositions.insert(shot.sortOrder);
        for (const auto& candidate : shot.designCandidates) {
            if (candidateIds.contains(candidate.id)) {
                if (error) *error = QStringLiteral("分镜路线版本包含重复候选身份。");
                return false;
            }
            candidateIds.insert(candidate.id);
        }
        parsedShots.append(shot);
    }
    QHash<QString, QStringList> parsedLinks;
    for (const auto& value : snapshot.value(QStringLiteral("visualReferenceLinks")).toArray()) {
        if (!value.isObject()) {
            if (error) *error = QStringLiteral("分镜路线版本的视觉参考关联格式无效。");
            return false;
        }
        const auto object = value.toObject();
        static const QSet<QString> linkKeys{QStringLiteral("referenceId"), QStringLiteral("shotIds")};
        for (auto it = object.begin(); it != object.end(); ++it) {
            if (!linkKeys.contains(it.key())) {
                if (error) *error = QStringLiteral("分镜路线版本的视觉参考关联包含无法识别的字段。");
                return false;
            }
        }
        if (!object.value(QStringLiteral("referenceId")).isString()) {
            if (error) *error = QStringLiteral("分镜路线版本的视觉参考身份格式无效。");
            return false;
        }
        const QString referenceId = object.value(QStringLiteral("referenceId")).toString();
        QStringList linkedShotIds;
        if (QUuid::fromString(referenceId).isNull() || parsedLinks.contains(referenceId)
            || !readStringArray(object.value(QStringLiteral("shotIds")), &linkedShotIds)) {
            if (error) *error = QStringLiteral("分镜路线版本的视觉参考关联身份无效。");
            return false;
        }
        QSet<QString> uniqueLinks;
        for (const QString& shotId : linkedShotIds) {
            if (!shotIds.contains(shotId) || uniqueLinks.contains(shotId)) {
                if (error) *error = QStringLiteral("分镜路线版本的视觉参考指向不存在或重复的镜头。");
                return false;
            }
            uniqueLinks.insert(shotId);
        }
        parsedLinks.insert(referenceId, linkedShotIds);
    }
    if (shots) *shots = parsedShots;
    if (referenceLinks) *referenceLinks = parsedLinks;
    if (error) error->clear();
    return true;
}

} // 命名空间

QVariantList ProjectController::shotWorkflowStatuses() const
{
    return shotWorkflowChoices();
}

bool ProjectController::setShotWorkflowStatus(const QString& projectId, const QString& episodeId,
                                              const QVariantMap& baseline, const QString& status)
{
    if (!ensureNoPackageTask()) return false;
    auto* episode = selectedEpisode();
    if (!episode || projectId != currentProjectId() || episodeId != episode->id) {
        setError(QStringLiteral("作品或剧集已切换，请重新核对镜头制作进度。"));
        return false;
    }
    if (!isShotWorkflowStatus(status)) {
        setError(QStringLiteral("镜头制作进度无效，请选择列表中的标记。"));
        return false;
    }
    const auto shotId = baseline.value(QStringLiteral("id")).toString();
    const auto current = shots();
    const auto snapshot = std::find_if(current.cbegin(), current.cend(), [&](const auto& value) {
        return value.toMap().value(QStringLiteral("id")).toString() == shotId;
    });
    if (snapshot == current.cend()
        || QJsonObject::fromVariantMap(snapshot->toMap()) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("镜头内容、顺序或进度已变化，请重新核对后设置制作进度。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const auto& value) {
        return value.id == shotId;
    });
    clearError();
    if (shot->workflowStatus == status) return true;
    // 仅修改人工进度，不确认正文、不发起生成，也不改写素材。
    shot->workflowStatus = status;
    markDraftChanged();
    return true;
}

bool ProjectController::setShotScene(const QString& shotId, const QString& sceneId)
{
    auto* episode = selectedEpisode();
    if (!episode) {
        setError(QStringLiteral("请先选择剧集。"));
        return false;
    }
    const auto shot = std::find_if(episode->shots.begin(), episode->shots.end(),
        [&](const ShotDraft& item) { return item.id == shotId; });
    if (shot == episode->shots.end()
        || std::none_of(episode->scenes.cbegin(), episode->scenes.cend(),
            [&](const SceneDraft& item) { return item.id == sceneId; })) {
        setError(QStringLiteral("镜头或所属场次不存在于当前剧集。"));
        return false;
    }
    clearError();
    if (shot->sceneId == sceneId) return true;
    // 调整所属场次时保留镜头身份及已有段落、设定和参考关联。
    shot->sceneId = sceneId;
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    markDraftChanged();
    return true;
}

bool ProjectController::updateShotDesign(const QString& projectId, const QString& episodeId,
                                        const QVariantMap& baseline, const QString& description,
                                        const QVariantMap& design)
{
    auto* episode = selectedEpisode();
    if (!episode || projectId != currentProjectId() || episodeId != episode->id) {
        setError(QStringLiteral("作品或剧集已切换，请重新打开镜头设计。"));
        return false;
    }
    const auto shotId = baseline.value(QStringLiteral("id")).toString();
    const auto current = shots();
    const auto snapshot = std::find_if(current.begin(), current.end(), [&](const QVariant& value) {
        return value.toMap().value(QStringLiteral("id")) == shotId;
    });
    // QML 往返会把 QStringList 转为 QVariantList，按相同内容比较，避免误判过期。
    if (snapshot == current.end()
        || QJsonObject::fromVariantMap(snapshot->toMap()) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("镜头内容、顺序或关联已变化，请重新打开设计后核对。"));
        return false;
    }
    ShotDesign candidate;
    QString error;
    if (!readShotDesign(QJsonObject::fromVariantMap(design), &candidate, &error)) {
        setError(error);
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& value) {
        return value.id == shotId;
    });
    if (shot == episode->shots.end()) return false;
    clearError();
    if (shot->design == candidate && shot->description == description) return true;
    shot->design = candidate;
    shot->description = description.isNull() ? QStringLiteral("") : description;
    for (auto& designCandidate : shot->designCandidates) {
        if (designCandidate.status == QStringLiteral("accepted"))
            designCandidate.status = QStringLiteral("candidate");
    }
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    markDraftChanged();
    return true;
}

QVariantMap ProjectController::storyboardVersionBaseline() const
{
    QVariantList shotSnapshots;
    for (const QVariant& value : shots()) {
        QVariantMap shot = value.toMap();
        QVariantList mediaLinks;
        for (const QVariant& mediaValue : shot.value(QStringLiteral("mediaAssets")).toList()) {
            const QVariantMap link = mediaValue.toMap();
            mediaLinks.append(QVariantMap{
                {QStringLiteral("assetId"), link.value(QStringLiteral("assetId"))},
                {QStringLiteral("usage"), link.value(QStringLiteral("usage"))},
                {QStringLiteral("sortOrder"), link.value(QStringLiteral("sortOrder"))}
            });
        }
        shot.insert(QStringLiteral("mediaAssets"), mediaLinks);
        shotSnapshots.append(shot);
    }
    QVariantList referenceLinks;
    const EpisodeDraft* episode = selectedEpisode();
    if (episode) {
        for (const VisualReferenceDraft& reference : episode->visualReferences) {
            referenceLinks.append(QVariantMap{
                {QStringLiteral("referenceId"), reference.id},
                {QStringLiteral("shotIds"), reference.shotIds}
            });
        }
    }
    return {
        {QStringLiteral("projectId"), currentProjectId()},
        {QStringLiteral("episodeId"), currentEpisodeId()},
        {QStringLiteral("shots"), shotSnapshots},
        {QStringLiteral("visualReferenceLinks"), referenceLinks}
    };
}

bool ProjectController::createStoryboardVersion(const QVariantMap& baseline, const QString& title)
{
    if (!ensureNoPackageTask()) return false;
    if (!hasOpenProject() || QJsonObject::fromVariantMap(baseline)
            != QJsonObject::fromVariantMap(storyboardVersionBaseline())) {
        setError(QStringLiteral("作品、剧集、镜头或视觉参考关联已变化，请刷新后再保存路线版本。"));
        return false;
    }
    if (title.trimmed().isEmpty() || title.trimmed().size() > 120) {
        setError(QStringLiteral("路线版本名称不能为空，且最多 120 个字符。"));
        return false;
    }
    const QJsonObject snapshot{
        {QStringLiteral("format"), QStringLiteral("sceneforge.storyboard-version.v1")},
        {QStringLiteral("episodeId"), currentEpisodeId()},
        {QStringLiteral("shots"), QJsonArray::fromVariantList(baseline.value(QStringLiteral("shots")).toList())},
        {QStringLiteral("visualReferenceLinks"), QJsonArray::fromVariantList(
             baseline.value(QStringLiteral("visualReferenceLinks")).toList())}
    };
    QString error;
    QList<ShotDraft> parsedShots;
    QHash<QString, QStringList> referenceLinks;
    if (!readStoryboardVersion(snapshot, &parsedShots, &referenceLinks, &error)) {
        setError(error.isEmpty() ? QStringLiteral("分镜路线版本校验失败，但没有返回详细原因。") : error);
        return false;
    }
    if (!m_repository.createStoryboardVersion(currentEpisodeId(), title, snapshot, &error)) {
        setError(error.isEmpty() ? QStringLiteral("无法保存分镜路线版本，但存储层没有返回详细原因。") : error);
        return false;
    }
    clearError();
    refreshHistory();
    return true;
}

QVariantMap ProjectController::previewStoryboardVersion(const QVariantMap& baseline,
                                                        const QString& versionId) const
{
    QVariantMap result{
        {QStringLiteral("canRestore"), false},
        {QStringLiteral("stale"), false},
        {QStringLiteral("addedCount"), 0},
        {QStringLiteral("removedCount"), 0},
        {QStringLiteral("changedCount"), 0},
        {QStringLiteral("referenceChangeCount"), 0},
        {QStringLiteral("blockedReasons"), QVariantList{}},
        {QStringLiteral("changes"), QVariantList{}}
    };
    const auto block = [&](const QString& reason) {
        auto reasons = result.value(QStringLiteral("blockedReasons")).toList();
        reasons.append(reason);
        result.insert(QStringLiteral("blockedReasons"), reasons);
    };
    if (!hasOpenProject() || !selectedEpisode()) {
        block(QStringLiteral("请先打开作品并选择剧集。"));
        return result;
    }
    if (QJsonObject::fromVariantMap(baseline)
        != QJsonObject::fromVariantMap(storyboardVersionBaseline())) {
        result.insert(QStringLiteral("stale"), true);
        block(QStringLiteral("镜头或视觉参考关联在打开预览后已变化，请重新生成恢复预览。"));
        return result;
    }
    const auto* episode = selectedEpisode();
    QString error;
    const QVariantList versions = m_repository.loadHistory(QStringLiteral("storyboard_version"),
                                                            episode->id, &error);
    if (!error.isEmpty()) {
        block(error);
        return result;
    }
    const auto version = std::find_if(versions.cbegin(), versions.cend(),
        [&](const QVariant& value) { return value.toMap().value(QStringLiteral("id")).toString() == versionId; });
    if (version == versions.cend()) {
        block(QStringLiteral("所选分镜路线版本不存在或不属于当前剧集。"));
        return result;
    }
    const QVariantMap versionEntry = version->toMap();
    result.insert(QStringLiteral("versionId"), versionId);
    result.insert(QStringLiteral("title"), versionEntry.value(QStringLiteral("summary")));
    result.insert(QStringLiteral("createdAt"), versionEntry.value(QStringLiteral("createdAt")));
    const QJsonDocument document = QJsonDocument::fromJson(
        versionEntry.value(QStringLiteral("snapshot")).toString().toUtf8());
    if (!document.isObject()) {
        block(QStringLiteral("所选分镜路线版本的数据无法读取。"));
        return result;
    }
    QList<ShotDraft> versionShots;
    QHash<QString, QStringList> versionReferenceLinks;
    if (!readStoryboardVersion(document.object(), &versionShots, &versionReferenceLinks, &error)
        || document.object().value(QStringLiteral("episodeId")).toString() != episode->id) {
        block(error.isEmpty() ? QStringLiteral("分镜路线版本不属于当前剧集。") : error);
        return result;
    }

    QSet<QString> sceneIds;
    QSet<QString> scriptBlockIds;
    QSet<QString> bibleItemIds;
    QSet<QString> otherEpisodeShotIds;
    QSet<QString> otherEpisodeCandidateIds;
    for (const SceneDraft& scene : episode->scenes) sceneIds.insert(scene.id);
    for (const ScriptBlockDraft& scriptBlock : episode->scriptBlocks) scriptBlockIds.insert(scriptBlock.id);
    for (const BibleItemDraft& bibleItem : m_draft.bibleItems) bibleItemIds.insert(bibleItem.id);
    for (const EpisodeDraft& otherEpisode : m_draft.episodes) {
        if (otherEpisode.id == episode->id) continue;
        for (const ShotDraft& shot : otherEpisode.shots) {
            otherEpisodeShotIds.insert(shot.id);
            for (const auto& candidate : shot.designCandidates) otherEpisodeCandidateIds.insert(candidate.id);
        }
    }
    QSet<QString> existingReferenceIds;
    for (const VisualReferenceDraft& reference : episode->visualReferences)
        existingReferenceIds.insert(reference.id);
    QSet<QString> versionShotIds;
    QSet<QString> versionCandidateIds;
    for (const ShotDraft& shot : versionShots) {
        versionShotIds.insert(shot.id);
        if (otherEpisodeShotIds.contains(shot.id))
            block(QStringLiteral("路线版本中的镜头身份已转移到其他剧集，不能安全恢复。"));
        if (!sceneIds.contains(shot.sceneId))
            block(QStringLiteral("路线版本中的镜头引用了当前已不存在的场次：") + shot.title);
        for (const QString& blockId : shot.scriptBlockIds)
            if (!scriptBlockIds.contains(blockId))
                block(QStringLiteral("路线版本中的镜头引用了当前已不存在的剧本段落：") + shot.title);
        for (const QString& itemId : shot.bibleItemIds)
            if (!bibleItemIds.contains(itemId))
                block(QStringLiteral("路线版本中的镜头引用了当前已不存在的创作圣经条目：") + shot.title);
        for (const ShotMediaLinkDraft& link : shot.mediaAssets) {
            const auto asset = std::find_if(m_draft.mediaAssets.cbegin(), m_draft.mediaAssets.cend(),
                [&link](const MediaAssetDraft& item) { return item.id == link.assetId; });
            if (asset == m_draft.mediaAssets.cend()
                || !isShotMediaUsage(asset->mediaType, link.usage)) {
                block(QStringLiteral("路线版本中的镜头引用了当前已不存在或用途不匹配的媒体素材：")
                      + shot.title);
            }
        }
        for (const auto& candidate : shot.designCandidates) {
            if (versionCandidateIds.contains(candidate.id) || otherEpisodeCandidateIds.contains(candidate.id))
                block(QStringLiteral("路线版本中的候选身份与其他镜头冲突。"));
            versionCandidateIds.insert(candidate.id);
        }
    }
    for (auto it = versionReferenceLinks.cbegin(); it != versionReferenceLinks.cend(); ++it)
        if (!existingReferenceIds.contains(it.key()))
            block(QStringLiteral("路线版本引用的视觉参考已不存在，恢复不会自动重建图片资产。"));

    const QVariantList currentShots = shots();
    QHash<QString, QVariantMap> currentById;
    for (const QVariant& value : currentShots) {
        const QVariantMap shot = value.toMap();
        currentById.insert(shot.value(QStringLiteral("id")).toString(), shot);
    }
    QHash<QString, QVariantMap> versionById;
    const QJsonArray versionShotArray = document.object().value(QStringLiteral("shots")).toArray();
    for (const QJsonValue& value : versionShotArray) {
        const QJsonObject shot = value.toObject();
        QVariantMap shotMap = shot.toVariantMap();
        const QString shotId = shot.value(QStringLiteral("id")).toString();
        if (!shot.contains(QStringLiteral("mediaAssets")) && currentById.contains(shotId)) {
            // 老路线版本未记录媒体关联，恢复时沿用当前稳定镜头身份上的关联。
            shotMap.insert(QStringLiteral("mediaAssets"),
                currentById.value(shotId).value(QStringLiteral("mediaAssets")));
        }
        versionById.insert(shotId, shotMap);
    }
    QVariantList changes;
    int addedCount = 0;
    int removedCount = 0;
    int changedCount = 0;
    for (const ShotDraft& shot : versionShots) {
        if (!currentById.contains(shot.id)) {
            ++addedCount;
            changes.append(QVariantMap{{QStringLiteral("type"), QStringLiteral("added")},
                {QStringLiteral("title"), shot.title}, {QStringLiteral("id"), shot.id}});
        } else if (QJsonObject::fromVariantMap(currentById.value(shot.id))
                   != QJsonObject::fromVariantMap(versionById.value(shot.id))) {
            ++changedCount;
            changes.append(QVariantMap{{QStringLiteral("type"), QStringLiteral("changed")},
                {QStringLiteral("title"), shot.title}, {QStringLiteral("id"), shot.id}});
        }
    }
    for (const QVariant& value : currentShots) {
        const QVariantMap shot = value.toMap();
        if (versionShotIds.contains(shot.value(QStringLiteral("id")).toString())) continue;
        ++removedCount;
        changes.append(QVariantMap{{QStringLiteral("type"), QStringLiteral("removed")},
            {QStringLiteral("title"), shot.value(QStringLiteral("title"))},
            {QStringLiteral("id"), shot.value(QStringLiteral("id"))}});
    }
    QHash<QString, QStringList> currentReferenceLinks;
    for (const VisualReferenceDraft& reference : episode->visualReferences)
        currentReferenceLinks.insert(reference.id, reference.shotIds);
    int referenceChangeCount = 0;
    for (auto it = versionReferenceLinks.cbegin(); it != versionReferenceLinks.cend(); ++it)
        if (currentReferenceLinks.value(it.key()) != it.value()) ++referenceChangeCount;
    for (auto it = currentReferenceLinks.cbegin(); it != currentReferenceLinks.cend(); ++it)
        if (!versionReferenceLinks.contains(it.key()) && !it.value().isEmpty()) ++referenceChangeCount;

    result.insert(QStringLiteral("addedCount"), addedCount);
    result.insert(QStringLiteral("removedCount"), removedCount);
    result.insert(QStringLiteral("changedCount"), changedCount);
    result.insert(QStringLiteral("referenceChangeCount"), referenceChangeCount);
    result.insert(QStringLiteral("changes"), changes);
    result.insert(QStringLiteral("canRestore"), result.value(QStringLiteral("blockedReasons")).toList().isEmpty());
    return result;
}

bool ProjectController::restoreStoryboardVersion(const QVariantMap& baseline, const QString& versionId)
{
    if (!ensureNoPackageTask()) return false;
    const QVariantMap preview = previewStoryboardVersion(baseline, versionId);
    const auto reasons = preview.value(QStringLiteral("blockedReasons")).toList();
    if (!preview.value(QStringLiteral("canRestore")).toBool()) {
        setError(reasons.isEmpty() ? QStringLiteral("分镜路线不能安全恢复，请刷新预览。")
                                  : reasons.first().toString());
        return false;
    }
    auto* episode = selectedEpisode();
    if (!episode) {
        setError(QStringLiteral("请先选择剧集。"));
        return false;
    }
    const QVariantList versions = m_repository.loadHistory(QStringLiteral("storyboard_version"),
                                                            episode->id, nullptr);
    const auto version = std::find_if(versions.cbegin(), versions.cend(),
        [&](const QVariant& value) { return value.toMap().value(QStringLiteral("id")).toString() == versionId; });
    if (version == versions.cend()) {
        setError(QStringLiteral("所选分镜路线版本已不存在。"));
        return false;
    }
    const QVariantMap versionEntry = version->toMap();
    const QJsonDocument document = QJsonDocument::fromJson(
        versionEntry.value(QStringLiteral("snapshot")).toString().toUtf8());
    QList<ShotDraft> restoredShots;
    QHash<QString, QStringList> restoredReferenceLinks;
    QString error;
    if (!readStoryboardVersion(document.object(), &restoredShots, &restoredReferenceLinks, &error)) {
        setError(error);
        return false;
    }
    QSet<QString> snapshotsWithMediaLinks;
    for (const QJsonValue& value : document.object().value(QStringLiteral("shots")).toArray()) {
        const QJsonObject shotObject = value.toObject();
        if (shotObject.contains(QStringLiteral("mediaAssets")))
            snapshotsWithMediaLinks.insert(shotObject.value(QStringLiteral("id")).toString());
    }
    for (ShotDraft& restoredShot : restoredShots) {
        if (snapshotsWithMediaLinks.contains(restoredShot.id)) continue;
        const auto currentShot = std::find_if(episode->shots.cbegin(), episode->shots.cend(),
            [&restoredShot](const ShotDraft& item) { return item.id == restoredShot.id; });
        if (currentShot != episode->shots.cend()) restoredShot.mediaAssets = currentShot->mediaAssets;
    }
    const QString timestamp = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const QString backupTitle = QStringLiteral("恢复前自动快照 · %1 · %2")
                                    .arg(preview.value(QStringLiteral("title")).toString(), timestamp).left(120);
    const QJsonObject currentSnapshot{
        {QStringLiteral("format"), QStringLiteral("sceneforge.storyboard-version.v1")},
        {QStringLiteral("episodeId"), episode->id},
        {QStringLiteral("shots"), QJsonArray::fromVariantList(baseline.value(QStringLiteral("shots")).toList())},
        {QStringLiteral("visualReferenceLinks"), QJsonArray::fromVariantList(
             baseline.value(QStringLiteral("visualReferenceLinks")).toList())}
    };
    if (!m_repository.createStoryboardVersion(episode->id, backupTitle, currentSnapshot, &error)) {
        setError(error);
        return false;
    }
    episode->shots = restoredShots;
    for (qsizetype index = 0; index < episode->shots.size(); ++index)
        episode->shots[index].sortOrder = static_cast<int>(index);
    for (VisualReferenceDraft& reference : episode->visualReferences)
        reference.shotIds = restoredReferenceLinks.value(reference.id);
    invalidateConfirmation(episode);
    clearError();
    refreshHistory();
    markDraftChanged();
    return true;
}

bool ProjectController::saveShotDesignCandidate(const QString& projectId, const QString& episodeId,
                                                const QVariantMap& baseline, const QString& title,
                                                const QString& description, const QVariantMap& design)
{
    if (!ensureNoPackageTask()) return false;
    auto* episode = selectedEpisode();
    if (!episode || projectId != currentProjectId() || episodeId != episode->id) {
        setError(QStringLiteral("作品或剧集已切换，请重新打开镜头设计。"));
        return false;
    }
    const QString shotId = baseline.value(QStringLiteral("id")).toString();
    const auto current = shots();
    const auto snapshot = std::find_if(current.cbegin(), current.cend(), [&](const QVariant& value) {
        return value.toMap().value(QStringLiteral("id")).toString() == shotId;
    });
    if (snapshot == current.cend()
        || QJsonObject::fromVariantMap(snapshot->toMap()) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("镜头内容、顺序或关联已变化，请重新打开设计后保存候选。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& value) {
        return value.id == shotId;
    });
    if (shot == episode->shots.end()) return false;
    if (shot->designCandidates.size() >= 50) {
        setError(QStringLiteral("一个镜头最多保留 50 个设计候选，请先整理已有候选。"));
        return false;
    }
    ShotDesignCandidateDraft candidate;
    candidate.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    candidate.title = title.trimmed();
    candidate.description = description.isNull() ? QStringLiteral("") : description;
    candidate.status = QStringLiteral("candidate");
    candidate.createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    QString error;
    if (!readShotDesign(QJsonObject::fromVariantMap(design), &candidate.design, &error)) {
        setError(error);
        return false;
    }
    auto candidates = shot->designCandidates;
    candidates.append(candidate);
    if (!validateShotDesignCandidates(candidates, &error)) {
        setError(error);
        return false;
    }
    shot->designCandidates = candidates;
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::setShotDesignCandidateRejected(const QString& projectId,
                                                        const QString& episodeId,
                                                        const QVariantMap& baseline,
                                                        const QString& candidateId,
                                                        bool rejected)
{
    if (!ensureNoPackageTask()) return false;
    auto* episode = selectedEpisode();
    if (!episode || projectId != currentProjectId() || episodeId != episode->id) {
        setError(QStringLiteral("作品或剧集已切换，请重新打开镜头设计。"));
        return false;
    }
    const QString shotId = baseline.value(QStringLiteral("id")).toString();
    const auto current = shots();
    const auto snapshot = std::find_if(current.cbegin(), current.cend(), [&](const QVariant& value) {
        return value.toMap().value(QStringLiteral("id")).toString() == shotId;
    });
    if (snapshot == current.cend()
        || QJsonObject::fromVariantMap(snapshot->toMap()) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("镜头内容、顺序或关联已变化，请重新打开设计后调整候选。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& value) {
        return value.id == shotId;
    });
    if (shot == episode->shots.end()) return false;
    auto candidate = std::find_if(shot->designCandidates.begin(), shot->designCandidates.end(),
        [&](const ShotDesignCandidateDraft& value) { return value.id == candidateId; });
    if (candidate == shot->designCandidates.end() || candidate->status == QStringLiteral("accepted")) {
        setError(QStringLiteral("候选不存在，或当前已采用；请先选择其他候选。"));
        return false;
    }
    const QString status = rejected ? QStringLiteral("rejected") : QStringLiteral("candidate");
    if (candidate->status == status) return true;
    candidate->status = status;
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::adoptShotDesignCandidate(const QString& projectId, const QString& episodeId,
                                                 const QVariantMap& baseline,
                                                 const QString& candidateId)
{
    if (!ensureNoPackageTask()) return false;
    auto* episode = selectedEpisode();
    if (!episode || projectId != currentProjectId() || episodeId != episode->id) {
        setError(QStringLiteral("作品或剧集已切换，请重新打开镜头设计。"));
        return false;
    }
    const QString shotId = baseline.value(QStringLiteral("id")).toString();
    const auto current = shots();
    const auto snapshot = std::find_if(current.cbegin(), current.cend(), [&](const QVariant& value) {
        return value.toMap().value(QStringLiteral("id")).toString() == shotId;
    });
    if (snapshot == current.cend()
        || QJsonObject::fromVariantMap(snapshot->toMap()) != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("镜头内容、顺序或关联已变化，请重新打开设计后采用候选。"));
        return false;
    }
    auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& value) {
        return value.id == shotId;
    });
    if (shot == episode->shots.end()) return false;
    auto candidate = std::find_if(shot->designCandidates.begin(), shot->designCandidates.end(),
        [&](const ShotDesignCandidateDraft& value) { return value.id == candidateId; });
    if (candidate == shot->designCandidates.end() || candidate->status == QStringLiteral("rejected")) {
        setError(QStringLiteral("所选候选不存在或已拒绝，请先恢复候选后再采用。"));
        return false;
    }
    for (auto& existing : shot->designCandidates) {
        if (existing.status == QStringLiteral("accepted")) existing.status = QStringLiteral("candidate");
    }
    candidate->status = QStringLiteral("accepted");
    shot->design = candidate->design;
    shot->description = candidate->description;
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

bool ProjectController::moveShot(const QString& shotId, int direction)
{
    auto* episode = selectedEpisode();
    if (!episode || (direction != -1 && direction != 1)) {
        setError(QStringLiteral("请先选择剧集，并使用上移或下移调整镜头。"));
        return false;
    }
    const auto shot = std::find_if(episode->shots.begin(), episode->shots.end(), [&](const ShotDraft& value) {
        return value.id == shotId;
    });
    if (shot == episode->shots.end()) {
        setError(QStringLiteral("所选镜头不存在。"));
        return false;
    }
    const auto index = std::distance(episode->shots.begin(), shot);
    const auto target = index + direction;
    if (target < 0 || target >= episode->shots.size()) {
        setError(QStringLiteral("镜头已位于顺序边界。"));
        return false;
    }
    // 只调整显示位置，不重建镜头身份或更换任何引用目标。
    std::swap(episode->shots[index], episode->shots[target]);
    for (qsizetype i = 0; i < episode->shots.size(); ++i) episode->shots[i].sortOrder = static_cast<int>(i);
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    return true;
}

} // 命名空间 sceneforge::project
