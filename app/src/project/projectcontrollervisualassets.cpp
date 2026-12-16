#include "projectcontroller.h"
#include "visualasset.h"
#include <QByteArray>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QJsonDocument>
#include <QJsonArray>
#include <QSet>
#include <QUuid>
#include <algorithm>

namespace sceneforge::project {
namespace {
bool same(const QVariantMap& a, const QVariantMap& b) { return !a.isEmpty() && QJsonObject::fromVariantMap(a) == QJsonObject::fromVariantMap(b); }
QString userPromptFromRequest(const QString& request)
{
    const QString prefix = QStringLiteral("用户的图片创作要求：\n");
    const QString separator = QStringLiteral("\n\n用户选择的视觉上下文（不含未勾选资料）：\n");
    if (!request.startsWith(prefix)) return request.left(4000);
    const qsizetype start = prefix.size();
    const qsizetype end = request.indexOf(separator, start);
    return request.mid(start, end < 0 ? -1 : end - start).left(4000);
}
void metadataInto(QVariantMap& asset, const QVariantMap& input)
{
    for (const auto& key : {"source", "rightsStatus", "rightsNote", "status", "prompt", "service", "generatedAt"})
        if (input.contains(key)) asset.insert(key, input.value(key).toString());
}
}
QVariantMap ProjectController::visualReferenceSnapshot(const QString& referenceId) const
{
    for (const auto& value : visualReferences()) if (value.toMap().value("id") == referenceId)
        return {{"projectId", currentProjectId()}, {"episodeId", currentEpisodeId()}, {"reference", value}};
    return {};
}

QVariantMap ProjectController::visualGenerationSnapshot(
    const QString& referenceId, const QVariantMap& requestedOptions) const
{
    const QVariantMap reference = visualReferenceSnapshot(referenceId)
                                     .value(QStringLiteral("reference")).toMap();
    const QVariantMap identity = visualReferenceSnapshot(referenceId);
    if (reference.isEmpty() || identity.isEmpty()) {
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("error"), QStringLiteral("视觉参考不存在或当前作品未打开。")}};
    }

    const QVariantList referenceAssets = reference.value(QStringLiteral("assets")).toList();
    const QStringList linkedShotIds = reference.value(QStringLiteral("shotIds")).toStringList();
    const QStringList linkedBibleIds = reference.value(QStringLiteral("bibleItemIds")).toStringList();
    QStringList selectedAssetIds = requestedOptions.value(QStringLiteral("assetIds")).toStringList();
    selectedAssetIds.removeDuplicates();
    if (selectedAssetIds.size() > 4) {
        return {{QStringLiteral("valid"), false},
                {QStringLiteral("error"), QStringLiteral("最多选择 4 张参考图片参与生成。")}};
    }
    QVariantList selectedAssets;
    QVariantList sourceManifest;
    for (const QString& assetId : selectedAssetIds) {
        const auto found = std::find_if(referenceAssets.cbegin(), referenceAssets.cend(),
            [&](const QVariant& value) { return value.toMap().value(QStringLiteral("id")).toString() == assetId; });
        if (found == referenceAssets.cend()) {
            return {{QStringLiteral("valid"), false},
                    {QStringLiteral("error"), QStringLiteral("所选参考图片已不属于当前视觉参考，请刷新后重试。")}};
        }
        const QVariantMap asset = found->toMap();
        const QString status = asset.value(QStringLiteral("status")).toString();
        if (status != QStringLiteral("candidate") && status != QStringLiteral("accepted")) {
            return {{QStringLiteral("valid"), false},
                    {QStringLiteral("error"), QStringLiteral("已拒绝或归档的图片不能作为生成输入。")}};
        }
        selectedAssets.append(QVariantMap{
            {QStringLiteral("id"), assetId},
            {QStringLiteral("source"), asset.value(QStringLiteral("source"))},
            {QStringLiteral("sha256"), asset.value(QStringLiteral("sha256"))},
            {QStringLiteral("status"), status}
        });
        sourceManifest.append(QVariantMap{
            {QStringLiteral("type"), QStringLiteral("reference_image")},
            {QStringLiteral("id"), assetId},
            {QStringLiteral("label"), asset.value(QStringLiteral("source"))}
        });
    }

    const QVariantMap options{
        {QStringLiteral("includeDescription"), requestedOptions.value(QStringLiteral("includeDescription"), true).toBool()},
        {QStringLiteral("includeScene"), requestedOptions.value(QStringLiteral("includeScene"), true).toBool()},
        {QStringLiteral("includeShots"), requestedOptions.value(QStringLiteral("includeShots"), false).toBool()},
        {QStringLiteral("includeBible"), requestedOptions.value(QStringLiteral("includeBible"), false).toBool()},
        {QStringLiteral("includeScript"), requestedOptions.value(QStringLiteral("includeScript"), false).toBool()},
        {QStringLiteral("assetIds"), selectedAssetIds}
    };
    QVariantMap selectedContext;
    if (options.value(QStringLiteral("includeDescription")).toBool()) {
        selectedContext.insert(QStringLiteral("visualReference"), QVariantMap{
            {QStringLiteral("title"), reference.value(QStringLiteral("title"))},
            {QStringLiteral("description"), reference.value(QStringLiteral("description"))},
            {QStringLiteral("usage"), reference.value(QStringLiteral("usage"))}
        });
        sourceManifest.prepend(QVariantMap{
            {QStringLiteral("type"), QStringLiteral("visual_reference")},
            {QStringLiteral("id"), referenceId},
            {QStringLiteral("label"), reference.value(QStringLiteral("title"))}
        });
    }
    if (options.value(QStringLiteral("includeScene")).toBool()
        && !reference.value(QStringLiteral("sceneId")).toString().isEmpty()) {
        const QString sceneId = reference.value(QStringLiteral("sceneId")).toString();
        const auto scenes = this->scenes();
        const auto found = std::find_if(scenes.cbegin(), scenes.cend(), [&](const QVariant& value) {
            return value.toMap().value(QStringLiteral("id")).toString() == sceneId;
        });
        if (found != scenes.cend()) {
            const QVariantMap scene = found->toMap();
            selectedContext.insert(QStringLiteral("scene"), QVariantMap{
                {QStringLiteral("id"), sceneId},
                {QStringLiteral("title"), scene.value(QStringLiteral("title"))},
                {QStringLiteral("goal"), scene.value(QStringLiteral("goal"))},
                {QStringLiteral("conflictOrTurn"), scene.value(QStringLiteral("conflictOrTurn"))},
                {QStringLiteral("targetDurationSeconds"), scene.value(QStringLiteral("targetDurationSeconds"))},
                {QStringLiteral("breakdown"), scene.value(QStringLiteral("breakdown"))}
            });
            sourceManifest.append(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("scene")},
                {QStringLiteral("id"), sceneId},
                {QStringLiteral("label"), scene.value(QStringLiteral("title"))}
            });
        } else {
            return {{QStringLiteral("valid"), false},
                    {QStringLiteral("error"), QStringLiteral("已关联场次不存在；请先修复视觉参考关联。")}};
        }
    }
    if (options.value(QStringLiteral("includeShots")).toBool()) {
        QVariantList selectedShots;
        const QVariantList allShots = shots();
        for (const QString& shotId : linkedShotIds) {
            const auto found = std::find_if(allShots.cbegin(), allShots.cend(), [&](const QVariant& value) {
                return value.toMap().value(QStringLiteral("id")).toString() == shotId;
            });
            if (found == allShots.cend()) continue;
            const QVariantMap shot = found->toMap();
            selectedShots.append(QVariantMap{
                {QStringLiteral("id"), shotId},
                {QStringLiteral("sceneId"), shot.value(QStringLiteral("sceneId"))},
                {QStringLiteral("title"), shot.value(QStringLiteral("title"))},
                {QStringLiteral("description"), shot.value(QStringLiteral("description"))},
                {QStringLiteral("design"), shot.value(QStringLiteral("design"))}
            });
            sourceManifest.append(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("shot")},
                {QStringLiteral("id"), shotId},
                {QStringLiteral("label"), found->toMap().value(QStringLiteral("title"))}
            });
        }
        if (selectedShots.size() != linkedShotIds.size()) {
            return {{QStringLiteral("valid"), false},
                    {QStringLiteral("error"), QStringLiteral("一个或多个关联镜头不存在；请先修复视觉参考关联。")}};
        }
        selectedContext.insert(QStringLiteral("shots"), selectedShots);
    }
    if (options.value(QStringLiteral("includeScript")).toBool()) {
        QSet<QString> selectedBlockIds;
        if (!reference.value(QStringLiteral("sceneId")).toString().isEmpty()) {
            const QString sceneId = reference.value(QStringLiteral("sceneId")).toString();
            for (const QVariant& value : scriptBlocks()) {
                const QVariantMap block = value.toMap();
                if (block.value(QStringLiteral("sceneId")).toString() == sceneId
                    && !block.value(QStringLiteral("text")).toString().trimmed().isEmpty()) {
                    selectedBlockIds.insert(block.value(QStringLiteral("id")).toString());
                }
            }
        }
        const QVariantList allShots = shots();
        for (const QString& shotId : linkedShotIds) {
            const auto found = std::find_if(allShots.cbegin(), allShots.cend(), [&](const QVariant& value) {
                return value.toMap().value(QStringLiteral("id")).toString() == shotId;
            });
            if (found == allShots.cend()) {
                return {{QStringLiteral("valid"), false},
                        {QStringLiteral("error"), QStringLiteral("关联镜头不存在，无法确认剧本输入范围。")}};
            }
            for (const QString& blockId : found->toMap().value(QStringLiteral("scriptBlockIds")).toStringList())
                selectedBlockIds.insert(blockId);
        }
        QVariantList selectedBlocks;
        const QVariantList allBlocks = scriptBlocks();
        for (const QString& blockId : selectedBlockIds) {
            const auto found = std::find_if(allBlocks.cbegin(), allBlocks.cend(), [&](const QVariant& value) {
                return value.toMap().value(QStringLiteral("id")).toString() == blockId;
            });
            if (found == allBlocks.cend()) {
                return {{QStringLiteral("valid"), false},
                        {QStringLiteral("error"), QStringLiteral("关联剧本段落不存在，无法确认发送范围。")}};
            }
            const QVariantMap block = found->toMap();
            if (block.value(QStringLiteral("text")).toString().trimmed().isEmpty()) continue;
            selectedBlocks.append(QVariantMap{
                {QStringLiteral("id"), blockId},
                {QStringLiteral("sceneId"), block.value(QStringLiteral("sceneId"))},
                {QStringLiteral("blockType"), block.value(QStringLiteral("blockType"))},
                {QStringLiteral("text"), block.value(QStringLiteral("text"))}
            });
            sourceManifest.append(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("script_block")},
                {QStringLiteral("id"), blockId},
                {QStringLiteral("label"), block.value(QStringLiteral("blockType")).toString()
                    + QStringLiteral(" · ") + block.value(QStringLiteral("text")).toString().left(80)}
            });
        }
        selectedContext.insert(QStringLiteral("scriptBlocks"), selectedBlocks);
    }
    if (options.value(QStringLiteral("includeBible")).toBool()) {
        QVariantList selectedBibleItems;
        const QVariantList allBibleItems = bibleItems();
        for (const QString& bibleId : linkedBibleIds) {
            const auto found = std::find_if(allBibleItems.cbegin(), allBibleItems.cend(), [&](const QVariant& value) {
                return value.toMap().value(QStringLiteral("id")).toString() == bibleId;
            });
            if (found == allBibleItems.cend()) continue;
            selectedBibleItems.append(found->toMap());
            sourceManifest.append(QVariantMap{
                {QStringLiteral("type"), QStringLiteral("bible_item")},
                {QStringLiteral("id"), bibleId},
                {QStringLiteral("label"), found->toMap().value(QStringLiteral("name"))}
            });
        }
        if (selectedBibleItems.size() != linkedBibleIds.size()) {
            return {{QStringLiteral("valid"), false},
                    {QStringLiteral("error"), QStringLiteral("一个或多个关联设定不存在；请先修复视觉参考关联。")}};
        }
        selectedContext.insert(QStringLiteral("bibleItems"), selectedBibleItems);
    }

    QVariantList assetFingerprints;
    for (const QVariant& value : referenceAssets) {
        const QVariantMap asset = value.toMap();
        assetFingerprints.append(QVariantMap{
            {QStringLiteral("id"), asset.value(QStringLiteral("id"))},
            {QStringLiteral("sha256"), asset.value(QStringLiteral("sha256"))},
            {QStringLiteral("source"), asset.value(QStringLiteral("source"))},
            {QStringLiteral("status"), asset.value(QStringLiteral("status"))}
        });
    }
    QVariantMap referenceBaseline = reference;
    referenceBaseline.insert(QStringLiteral("assets"), assetFingerprints);
    const QVariantMap baseline{
        {QStringLiteral("projectId"), identity.value(QStringLiteral("projectId"))},
        {QStringLiteral("episodeId"), identity.value(QStringLiteral("episodeId"))},
        {QStringLiteral("reference"), referenceBaseline},
        {QStringLiteral("contextOptions"), options},
        {QStringLiteral("selectedContext"), selectedContext}
    };
    return {{QStringLiteral("valid"), true},
            {QStringLiteral("projectId"), identity.value(QStringLiteral("projectId"))},
            {QStringLiteral("episodeId"), identity.value(QStringLiteral("episodeId"))},
            {QStringLiteral("referenceId"), referenceId},
            {QStringLiteral("title"), reference.value(QStringLiteral("title"))},
            {QStringLiteral("contextOptions"), options},
            {QStringLiteral("selectedAssets"), selectedAssets},
            {QStringLiteral("selectedContext"), selectedContext},
            {QStringLiteral("sourceManifest"), sourceManifest},
            {QStringLiteral("baseline"), baseline}};
}

QList<QByteArray> ProjectController::visualGenerationReferenceImages(
    const QString& referenceId, const QStringList& assetIds, QString* error) const
{
    QString ignored;
    if (!error) error = &ignored;
    QList<QByteArray> images;
    qsizetype totalBytes = 0;
    const QVariantMap reference = visualReferenceSnapshot(referenceId)
                                     .value(QStringLiteral("reference")).toMap();
    const QVariantList assets = reference.value(QStringLiteral("assets")).toList();
    for (const QString& assetId : assetIds) {
        const auto found = std::find_if(assets.cbegin(), assets.cend(), [&](const QVariant& value) {
                return value.toMap().value(QStringLiteral("id")).toString() == assetId;
            });
        if (found == assets.cend()) {
            *error = QStringLiteral("所选参考图片已失效，请重新确认输入范围。");
            return {};
        }
        const QVariantMap asset = found->toMap();
        if (asset.value(QStringLiteral("status")).toString() != QStringLiteral("candidate")
            && asset.value(QStringLiteral("status")).toString() != QStringLiteral("accepted")) {
            *error = QStringLiteral("已拒绝或归档的图片不能作为生成输入。");
            return {};
        }
        const QString path = visualAssetFile(currentProjectPath(), asset);
        QFile input(path);
        if (path.isEmpty() || !input.open(QIODevice::ReadOnly)) {
            *error = QStringLiteral("参考图片缺失或摘要校验失败，未发送请求。");
            return {};
        }
        const QByteArray bytes = input.read(32 * 1024 * 1024 + 1);
        if (input.error() != QFileDevice::NoError || bytes.isEmpty()
            || bytes.size() > 32 * 1024 * 1024) {
            *error = QStringLiteral("参考图片读取失败或大小超出限制，未发送请求。");
            return {};
        }
        totalBytes += bytes.size();
        if (totalBytes > 20 * 1024 * 1024) {
            *error = QStringLiteral("参考图片总量超过 20 MiB，未发送请求。");
            return {};
        }
        images.append(bytes);
    }
    error->clear();
    return images;
}

bool ProjectController::saveAiImageCandidates(const QString& taskId,
                                               const QList<QByteArray>& images,
                                               const QVariantMap& usage,
                                               QString* error)
{
    QString ignored;
    if (!error) error = &ignored;
    if (!ensureNoPackageTask()) {
        *error = errorMessage();
        return false;
    }
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("image_generate")
        || task->status != QStringLiteral("running") || images.isEmpty() || images.size() > 4) {
        *error = QStringLiteral("图片生成任务已失效，或返回候选数量无效。");
        return false;
    }
    const QJsonObject manifest = QJsonDocument::fromJson(task->contextManifestJson.toUtf8()).object();
    const QString referenceId = task->targetId;
    const QVariantMap fresh = visualGenerationSnapshot(referenceId,
        manifest.value(QStringLiteral("contextOptions")).toObject().toVariantMap());
    const QVariantMap baseline = manifest.value(QStringLiteral("contextSnapshot")).toObject().toVariantMap();
    if (!fresh.value(QStringLiteral("valid")).toBool()
        || QJsonObject::fromVariantMap(fresh.value(QStringLiteral("baseline")).toMap())
            != QJsonObject::fromVariantMap(baseline)) {
        *error = QStringLiteral("生成期间视觉参考、所选资料或输入图片已变化；候选未保存。请重新查看发送范围。 ");
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    const QString episodeId = manifest.value(QStringLiteral("episodeId")).toString();
    if (!episode || episode->id != episodeId || m_repository.currentProject().id
            != manifest.value(QStringLiteral("projectId")).toString()) {
        *error = QStringLiteral("当前作品或剧集已切换；迟到的图片响应未保存。 ");
        return false;
    }
    auto reference = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(),
        [&](const VisualReferenceDraft& item) { return item.id == referenceId; });
    if (reference == episode->visualReferences.end() || reference->assets.size() + images.size() > 200) {
        *error = QStringLiteral("视觉参考不存在或候选数量已达到上限。 ");
        return false;
    }

    const EpisodeDraft previousEpisode = *episode;
    const AiGenerationTaskDraft previousTask = *task;
    QVariantList createdAssets;
    QStringList writtenPaths;
    QJsonArray idArray;
    const QString source = QStringLiteral("AI 生成：%1 / %2")
        .arg(task->serviceName, task->model);
    const QString prompt = userPromptFromRequest(task->requestText);
    const QString generatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    for (const QByteArray& bytes : images) {
        QVariantMap asset{
            {QStringLiteral("source"), source},
            {QStringLiteral("rightsStatus"), QStringLiteral("unknown")},
            {QStringLiteral("rightsNote"), QStringLiteral("生成服务的权利归属与使用条款需由用户核对。")},
            {QStringLiteral("status"), QStringLiteral("candidate")},
            {QStringLiteral("prompt"), prompt},
            {QStringLiteral("service"), task->serviceName + QStringLiteral(" / ") + task->model},
            {QStringLiteral("createdAt"), generatedAt},
            {QStringLiteral("generatedAt"), generatedAt},
            {QStringLiteral("generationTaskId"), taskId}
        };
        QString assetId;
        for (int attempt = 0; attempt < 4; ++attempt) {
            const QString candidateId = QUuid::createUuid().toString(QUuid::WithoutBraces);
            const QString assetDirectory = QDir(currentProjectPath())
                .filePath(QStringLiteral("media/originals/visual-assets"));
            if (!QFileInfo::exists(QDir(assetDirectory).filePath(candidateId + QStringLiteral(".png")))
                && !QFileInfo::exists(QDir(assetDirectory).filePath(candidateId + QStringLiteral(".jpg")))) {
                assetId = candidateId;
                break;
            }
        }
        if (assetId.isEmpty()) {
            for (const QString& path : writtenPaths) QFile::remove(path);
            *episode = previousEpisode;
            *task = previousTask;
            *error = QStringLiteral("无法为图片候选分配新的安全身份。 ");
            return false;
        }
        asset.insert(QStringLiteral("id"), assetId);
        QString storeError;
        if (!storeVisualImageBytes(currentProjectPath(), bytes, &asset, &storeError)) {
            for (const QString& path : writtenPaths) QFile::remove(path);
            *episode = previousEpisode;
            *task = previousTask;
            *error = storeError;
            return false;
        }
        writtenPaths.append(QDir(currentProjectPath()).filePath(asset.value(QStringLiteral("path")).toString()));
        idArray.append(asset.value(QStringLiteral("id")).toString());
        createdAssets.append(asset);
    }
    reference->assets.append(createdAssets);
    task->candidateText = QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("format"), QStringLiteral("sceneforge.visual-candidates.v1")},
        {QStringLiteral("assetIds"), idArray}
    }).toJson(QJsonDocument::Compact));
    task->usage = usage;
    task->status = QStringLiteral("succeeded");
    task->errorCategory.clear();
    task->errorMessage.clear();
    task->updatedAt = generatedAt;
    auto completedManifest = QJsonDocument::fromJson(task->contextManifestJson.toUtf8()).object();
    completedManifest.insert("generationCompletedAt", generatedAt);
    task->contextManifestJson = QString::fromUtf8(QJsonDocument(completedManifest).toJson(QJsonDocument::Compact));
    invalidateConfirmation(episode);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately(error)) {
        for (const QString& path : writtenPaths) QFile::remove(path);
        *episode = previousEpisode;
        *task = previousTask;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::adoptVisualImage(const QVariantMap& baseline, const QString& assetId)
{
    if (!ensureNoPackageTask()) return false;
    const QString referenceId = baseline.value(QStringLiteral("reference")).toMap()
                                    .value(QStringLiteral("id")).toString();
    if (!same(visualReferenceSnapshot(referenceId), baseline)) {
        setError(QStringLiteral("视觉参考或候选已变化，请重新核对后采用。"));
        return false;
    }
    EpisodeDraft* episode = selectedEpisode();
    auto reference = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(),
        [&](const VisualReferenceDraft& item) { return item.id == referenceId; });
    if (reference == episode->visualReferences.end()) {
        setError(QStringLiteral("视觉参考不存在。"));
        return false;
    }
    QVariantList assets = reference->assets;
    bool targetFound = false;
    for (QVariant& value : assets) {
        QVariantMap asset = value.toMap();
        const QString id = asset.value(QStringLiteral("id")).toString();
        const QString status = asset.value(QStringLiteral("status")).toString();
        if (id == assetId) {
            if (status != QStringLiteral("candidate") && status != QStringLiteral("accepted")) {
                setError(QStringLiteral("已拒绝或归档的图片不能采用。"));
                return false;
            }
            asset.insert(QStringLiteral("status"), QStringLiteral("accepted"));
            targetFound = true;
        } else if (status == QStringLiteral("accepted")) {
            // 采用新图时保留旧图记录和文件，只把旧图移入历史状态。
            asset.insert(QStringLiteral("status"), QStringLiteral("archived"));
        }
        value = asset;
    }
    if (!targetFound) {
        setError(QStringLiteral("候选图片不存在。"));
        return false;
    }
    QString validationError;
    if (!validateVisualAssets(QJsonArray::fromVariantList(assets), &validationError)) {
        setError(validationError);
        return false;
    }
    const QVariantList previous = reference->assets;
    reference->assets = assets;
    invalidateConfirmation(episode);
    clearError();
    markDraftChanged();
    if (!persistDraftImmediately()) {
        reference->assets = previous;
        emit draftChanged();
        return false;
    }
    return true;
}
QUrl ProjectController::visualImageUrl(const QString& referenceId, const QString& assetId) const
{
    // 视频参考可以跨集复用；只读预览按稳定身份查作品，不改变当前剧集或编辑快照。
    for (const EpisodeDraft& episode : m_draft.episodes) {
        for (const VisualReferenceDraft& reference : episode.visualReferences) {
            if (reference.id != referenceId) continue;
            for (const QVariant& value : reference.assets) {
                const QVariantMap asset = value.toMap();
                if (asset.value(QStringLiteral("id")).toString() != assetId) continue;
                const QString file = visualAssetFile(currentProjectPath(), asset);
                return file.isEmpty() ? QUrl() : QUrl::fromLocalFile(file);
            }
            return {};
        }
    }
    return {};
}
bool ProjectController::importVisualImage(const QVariantMap& baseline, const QUrl& source, const QVariantMap& metadata)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline) || !source.isLocalFile()) {
        setError(QStringLiteral("作品或视觉参考已变化，请重新打开图片窗口。")); return false;
    }
    auto* episode = selectedEpisode();
    auto ref = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(), [&](const auto& item) { return item.id == refId; });
    if (ref->assets.size() >= 200) { setError(QStringLiteral("每个参考最多 200 张图片。")); return false; }
    QVariantMap asset{{"source", QFileInfo(source.toLocalFile()).fileName()}, {"rightsStatus", "unknown"}, {"rightsNote", ""},
        {"status", "candidate"}, {"createdAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}};
    metadataInto(asset, metadata);
    QString error;
    if (!storeVisualImage(currentProjectPath(), source.toLocalFile(), &asset, &error)) { setError(error); return false; }
    ref->assets.append(asset);
    invalidateConfirmation(episode); clearError(); markDraftChanged();
    return persistDraftImmediately();
}
bool ProjectController::updateVisualImage(const QVariantMap& baseline, const QString& assetId, const QVariantMap& metadata)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline)) { setError(QStringLiteral("图片或参考已变化，请重新核对。")); return false; }
    auto* episode = selectedEpisode();
    auto ref = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(), [&](const auto& item) { return item.id == refId; });
    auto assets = ref->assets;
    bool found = false;
    const bool adopting = metadata.value(QStringLiteral("status")).toString()
        == QStringLiteral("accepted");
    for (auto& value : assets) {
        auto asset = value.toMap();
        if (asset.value("id") == assetId) {
            metadataInto(asset, metadata);
            value = asset;
            found = true;
        } else if (adopting && asset.value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted")) {
            asset.insert(QStringLiteral("status"), QStringLiteral("archived"));
            value = asset;
        }
    }
    QString error;
    if (!found || !validateVisualAssets(QJsonArray::fromVariantList(assets), &error)) { setError(error.isEmpty() ? QStringLiteral("图片不存在。") : error); return false; }
    ref->assets = assets;
    invalidateConfirmation(episode); clearError(); markDraftChanged(); return persistDraftImmediately();
}
bool ProjectController::removeVisualImage(const QVariantMap& baseline, const QString& assetId)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline)) { setError(QStringLiteral("图片或参考已变化，请重新核对。")); return false; }
    auto* episode = selectedEpisode();
    auto ref = std::find_if(episode->visualReferences.begin(), episode->visualReferences.end(), [&](const auto& item) { return item.id == refId; });
    const auto index = std::find_if(ref->assets.begin(), ref->assets.end(), [&](const auto& value) { return value.toMap().value("id") == assetId; });
    if (index == ref->assets.end()) { setError(QStringLiteral("图片不存在。")); return false; }
    ref->assets.erase(index);
    // 文件可能被复制的参考使用；只解除本参考记录，原件不从磁盘自动删除。
    invalidateConfirmation(episode); clearError(); markDraftChanged(); return persistDraftImmediately();
}
bool ProjectController::recoverVisualImage(const QVariantMap& baseline, const QString& assetId, const QUrl& source)
{
    if (!ensureNoPackageTask()) return false;
    const auto refId = baseline.value("reference").toMap().value("id").toString();
    if (!same(visualReferenceSnapshot(refId), baseline) || !source.isLocalFile()) { setError(QStringLiteral("作品或参考已变化。")); return false; }
    for (const auto& value : baseline.value("reference").toMap().value("assets").toList()) {
        auto asset = value.toMap();
        if (asset.value("id") != assetId) continue;
        QString error;
        if (!storeVisualImage(currentProjectPath(), source.toLocalFile(), &asset, &error)) { setError(error); return false; }
        clearError(); emit draftChanged(); return true;
    }
    setError(QStringLiteral("图片记录不存在。")); return false;
}
} // 命名空间 sceneforge::project
