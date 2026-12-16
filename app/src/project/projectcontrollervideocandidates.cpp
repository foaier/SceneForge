#include "projectcontroller.h"

#include "shotmediaasset.h"
#include "../ai/aivideotaskrecordcodec.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QTemporaryFile>
#include <QUuid>

#include <algorithm>

namespace sceneforge::project {
namespace {

bool isSupportedVideoFormat(const QString& format)
{
    return format == QStringLiteral("mp4") || format == QStringLiteral("mov")
           || format == QStringLiteral("m4v");
}

// 扩展名和供应商 MIME 可伪造；确认收到的是 ISO BMFF/QuickTime 容器后再落盘。
bool hasVideoContainerHeader(const QByteArray& content)
{
    return content.size() >= 12 && content.mid(4, 4) == QByteArrayLiteral("ftyp");
}

QVariantList videoCandidateMaps(const QList<ai::AiVideoCandidateRecord>& candidates)
{
    QVariantList result;
    for (const ai::AiVideoCandidateRecord& candidate : candidates) {
        result.append(QVariantMap{
            {QStringLiteral("id"), candidate.id},
            {QStringLiteral("mediaAssetId"), candidate.mediaAssetId},
            {QStringLiteral("providerCandidateId"), candidate.providerCandidateId},
            {QStringLiteral("format"), candidate.format},
            {QStringLiteral("durationMilliseconds"), candidate.durationMilliseconds},
            {QStringLiteral("audioStatus"), candidate.audioStatus},
            {QStringLiteral("reviewStatus"), candidate.reviewStatus},
            {QStringLiteral("rightsStatus"), candidate.rightsStatus},
            {QStringLiteral("generatedAt"), candidate.generatedAt},
            {QStringLiteral("contextFingerprint"), candidate.contextFingerprint},
            {QStringLiteral("metadata"), candidate.metadata.toVariantMap()}
        });
    }
    return result;
}

} // namespace

bool ProjectController::saveAiVideoCandidates(
    const QString& taskId,
    const QList<ai::AiVideoCandidatePayload>& payloads,
    QString* error)
{
    QString ignored;
    if (!error) error = &ignored;
    if (!ensureNoPackageTask()) {
        *error = errorMessage();
        return false;
    }
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("video_generate")
        || task->targetType != QStringLiteral("shot")
        || task->status != QStringLiteral("running")
        || payloads.isEmpty() || payloads.size() > 8) {
        *error = QStringLiteral("视频生成任务已失效，或返回候选数量无效。");
        return false;
    }

    QJsonObject manifest = QJsonDocument::fromJson(task->contextManifestJson.toUtf8()).object();
    ai::AiVideoTaskMetadata metadata;
    if (!ai::AiVideoTaskRecordCodec::decodeTaskMetadata(
            manifest.value(QStringLiteral("videoTask")).toObject(),
            task->targetType, task->targetId, &metadata, error)) {
        if (error->isEmpty()) *error = QStringLiteral("视频生成任务缺少有效的镜头身份快照。");
        return false;
    }
    if (metadata.kind != QStringLiteral("single") && metadata.kind != QStringLiteral("shot")) {
        *error = QStringLiteral("视频候选必须先关联到具体镜头子任务。");
        return false;
    }

    QList<ai::AiVideoCandidateRecord> candidates;
    const QJsonDocument oldCandidates = QJsonDocument::fromJson(task->candidateText.toUtf8());
    if (!oldCandidates.isArray()
        || !ai::AiVideoTaskRecordCodec::decodeCandidates(oldCandidates.array(), &candidates, error)
        || candidates.size() + payloads.size() > 32) {
        if (error->isEmpty()) *error = QStringLiteral("候选快照无效或数量超过上限。");
        return false;
    }
    EpisodeDraft* owningEpisode = nullptr;
    ShotDraft* shot = nullptr;
    for (EpisodeDraft& episode : m_draft.episodes) {
        const auto found = std::find_if(episode.shots.begin(), episode.shots.end(),
            [&task](const ShotDraft& value) { return value.id == task->targetId; });
        if (found != episode.shots.end()) {
            owningEpisode = &episode;
            shot = &*found;
            break;
        }
    }
    if (!shot || !owningEpisode
        || m_repository.currentProject().id != manifest.value(QStringLiteral("projectId")).toString()
        || (!manifest.value(QStringLiteral("episodeId")).toString().isEmpty()
            && manifest.value(QStringLiteral("episodeId")).toString() != owningEpisode->id)) {
        *error = QStringLiteral("候选对应的作品、剧集或稳定镜头已变化；迟到结果未保存。");
        return false;
    }
    const QString generatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const QString fingerprint = QString::fromLatin1(QCryptographicHash::hash(
        task->contextManifestJson.toUtf8(), QCryptographicHash::Sha256).toHex());
    const ProjectDraft previousDraft = m_draft;
    const AiGenerationTaskDraft previousTask = *task;
    QStringList writtenPaths;

    for (const ai::AiVideoCandidatePayload& payload : payloads) {
        const QString format = payload.format.trimmed().toLower();
        const QString expectedMimeType = format == QStringLiteral("mp4")
                                             ? QStringLiteral("video/mp4")
                                             : format == QStringLiteral("mov")
                                                   ? QStringLiteral("video/quicktime")
                                                   : QStringLiteral("video/x-m4v");
        if (!isSupportedVideoFormat(format) || payload.content.isEmpty()
            || !hasVideoContainerHeader(payload.content)
            || payload.content.size() > 512LL * 1024LL * 1024LL
            || (!payload.mimeType.isEmpty() && payload.mimeType != expectedMimeType)
            || payload.durationMilliseconds < 0 || payload.durationMilliseconds > 3600000
            || (payload.audioStatus != QStringLiteral("unknown")
                && payload.audioStatus != QStringLiteral("has_audio")
                && payload.audioStatus != QStringLiteral("silent"))) {
            *error = QStringLiteral("视频候选格式、体积、时长或声音状态无效；候选未保存。");
            goto rollback;
        }
        const QString pattern = QDir::temp().filePath(
            QStringLiteral("sceneforge-video-XXXXXX.") + format);
        QTemporaryFile temporary(pattern);
        temporary.setAutoRemove(true);
        if (!temporary.open() || temporary.write(payload.content) != payload.content.size()
            || !temporary.flush()) {
            *error = QStringLiteral("无法暂存视频候选内容；候选未保存。");
            goto rollback;
        }
        {
            MediaAssetDraft asset;
            QString assetError;
            if (!storeShotMediaAsset(currentProjectPath(), temporary.fileName(),
                                     QStringLiteral("video"), &asset, &assetError)) {
                *error = assetError;
                goto rollback;
            }
            asset.sourceType = QStringLiteral("generated");
            asset.sourceName = QStringLiteral("AI 视频候选 %1").arg(shot->title);
            asset.rightsStatus = QStringLiteral("unknown");
            writtenPaths.append(QDir(currentProjectPath()).filePath(asset.relativePath));
            m_draft.mediaAssets.append(asset);
            shot->mediaAssets.append(ShotMediaLinkDraft{
                asset.id, QStringLiteral("video_candidate"),
                static_cast<int>(shot->mediaAssets.size())});

            ai::AiVideoCandidateRecord candidate;
            candidate.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
            candidate.mediaAssetId = asset.id;
            candidate.providerCandidateId = payload.providerCandidateId.left(256);
            candidate.format = format;
            candidate.durationMilliseconds = payload.durationMilliseconds;
            candidate.audioStatus = payload.audioStatus;
            candidate.generatedAt = generatedAt;
            candidate.contextFingerprint = fingerprint;
            static const QSet<QString> safeMetadataKeys{
                QStringLiteral("seed"), QStringLiteral("aspectRatio"),
                QStringLiteral("resolution"), QStringLiteral("contentWarning"),
                QStringLiteral("providerStatus")};
            for (auto it = payload.metadata.cbegin(); it != payload.metadata.cend(); ++it) {
                if (!safeMetadataKeys.contains(it.key())) continue;
                if (it.value().canConvert<QString>()) {
                    const QString safeValue = it.value().toString().left(500);
                    candidate.metadata.insert(it.key(), safeValue);
                }
            }
            candidates.append(candidate);
        }
    }

    task = findAiTask(taskId);
    task->candidateText = QString::fromUtf8(QJsonDocument(
        ai::AiVideoTaskRecordCodec::encodeCandidates(candidates))
                                                  .toJson(QJsonDocument::Compact));
    task->status = QStringLiteral("succeeded");
    task->errorCategory.clear();
    task->errorMessage.clear();
    task->updatedAt = generatedAt;
    manifest.insert("generationCompletedAt", generatedAt);
    task->contextManifestJson = QString::fromUtf8(QJsonDocument(manifest).toJson(QJsonDocument::Compact));
    shot->contentStatus = QStringLiteral("draft");
    invalidateConfirmation(owningEpisode);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (persistDraftImmediately(error)) {
        clearError();
        return true;
    }

rollback:
    for (const QString& path : writtenPaths) QFile::remove(path);
    m_draft = previousDraft;
    emit aiGenerationTasksChanged();
    emit draftChanged();
    return false;
}

QVariantList ProjectController::aiVideoCandidates(const QString& taskId) const
{
    const AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("video_generate")) return {};
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(task->candidateText.toUtf8(), &parseError);
    QList<ai::AiVideoCandidateRecord> candidates;
    if (parseError.error != QJsonParseError::NoError || !document.isArray()
        || !ai::AiVideoTaskRecordCodec::decodeCandidates(document.array(), &candidates)) return {};
    return videoCandidateMaps(candidates);
}

QVariantMap ProjectController::aiVideoCandidateContextFreshness(const QString& taskId) const
{
    const AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("video_generate")
        || task->targetType != QStringLiteral("shot")) {
        return {{QStringLiteral("status"), QStringLiteral("unknown")},
                {QStringLiteral("message"), QStringLiteral("无法读取视频任务上下文。")}};
    }
    const QJsonObject manifest = QJsonDocument::fromJson(task->contextManifestJson.toUtf8()).object();
    const QJsonObject previous = manifest.value(QStringLiteral("generationBaseline")).toObject();
    if (previous.isEmpty()) {
        return {{QStringLiteral("status"), QStringLiteral("unknown")},
                {QStringLiteral("message"), QStringLiteral("此候选没有可比较的上下文快照。")}};
    }
    const QVariantMap options = manifest.value(QStringLiteral("contextOptions")).toObject()
                                   .toVariantMap();
    const QVariantMap currentSnapshot = videoGenerationSnapshot(task->targetId, options);
    if (!currentSnapshot.value(QStringLiteral("valid")).toBool()) {
        return {{QStringLiteral("status"), QStringLiteral("changed")},
                {QStringLiteral("message"), QStringLiteral("镜头或作品上下文已不存在。")},
                {QStringLiteral("changedSources"), QStringList{QStringLiteral("目标镜头或作品")}}};
    }
    const QJsonObject current = QJsonObject::fromVariantMap(
        currentSnapshot.value(QStringLiteral("baseline")).toMap());
    QStringList changed;
    const auto compare = [&previous, &current, &changed](const QString& key,
                                                        const QString& label) {
        if (previous.value(key) != current.value(key)) changed.append(label);
    };
    compare(QStringLiteral("projectId"), QStringLiteral("作品身份"));
    compare(QStringLiteral("episodeId"), QStringLiteral("剧集身份"));
    compare(QStringLiteral("sceneId"), QStringLiteral("场次信息"));
    compare(QStringLiteral("shotId"), QStringLiteral("镜头信息"));
    compare(QStringLiteral("selectedContext"), QStringLiteral("剧本、场景或设定资料"));
    compare(QStringLiteral("references"), QStringLiteral("视觉参考素材"));
    return {{QStringLiteral("status"), changed.isEmpty()
                ? QStringLiteral("current") : QStringLiteral("changed")},
        {QStringLiteral("changedSources"), changed},
        {QStringLiteral("message"), changed.isEmpty()
            ? QStringLiteral("当前引用资料与生成时快照一致。")
            : QStringLiteral("候选生成后，%1已变化。该提示仅比较资料快照，不判断画面内容是否一致。")
                  .arg(changed.join(QStringLiteral("、")))}};
}

QUrl ProjectController::aiVideoCandidateUrl(const QString& taskId,
                                            const QString& candidateId) const
{
    const AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("video_generate")
        || task->targetType != QStringLiteral("shot")) return {};
    const QJsonDocument document = QJsonDocument::fromJson(task->candidateText.toUtf8());
    QList<ai::AiVideoCandidateRecord> candidates;
    if (!document.isArray()
        || !ai::AiVideoTaskRecordCodec::decodeCandidates(document.array(), &candidates)) return {};
    const auto candidate = std::find_if(candidates.cbegin(), candidates.cend(),
        [&candidateId](const ai::AiVideoCandidateRecord& item) { return item.id == candidateId; });
    if (candidate == candidates.cend()) return {};
    const auto asset = std::find_if(m_draft.mediaAssets.cbegin(), m_draft.mediaAssets.cend(),
        [candidate](const MediaAssetDraft& item) {
            return item.id == candidate->mediaAssetId && item.mediaType == QStringLiteral("video")
                && item.sourceType == QStringLiteral("generated");
        });
    if (asset == m_draft.mediaAssets.cend()) return {};
    const bool linked = std::any_of(m_draft.episodes.cbegin(), m_draft.episodes.cend(),
        [task, candidate](const EpisodeDraft& episode) {
            return std::any_of(episode.shots.cbegin(), episode.shots.cend(),
                [task, candidate](const ShotDraft& shot) {
                    return shot.id == task->targetId
                        && std::any_of(shot.mediaAssets.cbegin(), shot.mediaAssets.cend(),
                            [candidate](const ShotMediaLinkDraft& link) {
                                return link.assetId == candidate->mediaAssetId
                                    && link.usage == QStringLiteral("video_candidate");
                            });
                });
        });
    if (!linked) return {};
    const QString path = shotMediaAssetFile(currentProjectPath(), *asset);
    if (path.isEmpty()) return {};
    const QString root = QFileInfo(currentProjectPath()).canonicalFilePath();
    const QFileInfo fileInfo(path);
    const QString canonicalPath = fileInfo.canonicalFilePath();
    if (root.isEmpty() || canonicalPath.isEmpty() || fileInfo.isSymLink()
        || !fileInfo.isFile() || fileInfo.size() != asset->fileSize) return {};
    const QString relativePath = QDir(root).relativeFilePath(canonicalPath);
    if (relativePath == QStringLiteral("..")
        || relativePath.startsWith(QStringLiteral("../"))
        || relativePath.startsWith(QStringLiteral("..\\"))) return {};
    QFile mediaFile(canonicalPath);
    if (!mediaFile.open(QIODevice::ReadOnly)) return {};
    QCryptographicHash hash(QCryptographicHash::Sha256);
    while (!mediaFile.atEnd()) {
        const QByteArray chunk = mediaFile.read(1024 * 1024);
        if (chunk.isEmpty() && mediaFile.error() != QFileDevice::NoError) return {};
        hash.addData(chunk);
    }
    if (QString::fromLatin1(hash.result().toHex()) != asset->sha256) return {};
    return QUrl::fromLocalFile(canonicalPath);
}

bool ProjectController::setAiVideoCandidateReviewStatus(const QString& taskId,
                                                        const QString& candidateId,
                                                        const QString& reviewStatus)
{
    if (!ensureNoPackageTask()) return false;
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("video_generate")
        || (reviewStatus != QStringLiteral("accepted")
            && reviewStatus != QStringLiteral("alternate")
            && reviewStatus != QStringLiteral("rejected"))) {
        setError(QStringLiteral("视频候选或审核状态无效。"));
        return false;
    }
    QList<ai::AiVideoCandidateRecord> candidates;
    const QJsonDocument document = QJsonDocument::fromJson(task->candidateText.toUtf8());
    QString error;
    if (!document.isArray()
        || !ai::AiVideoTaskRecordCodec::decodeCandidates(document.array(), &candidates, &error)) {
        setError(error.isEmpty() ? QStringLiteral("视频候选记录无效。") : error);
        return false;
    }
    auto candidate = std::find_if(candidates.begin(), candidates.end(),
        [&candidateId](const ai::AiVideoCandidateRecord& value) { return value.id == candidateId; });
    if (candidate == candidates.end()) {
        setError(QStringLiteral("找不到要审核的视频候选。"));
        return false;
    }
    const ProjectDraft previousDraft = m_draft;
    const QString shotId = task->targetId;
    if (reviewStatus == QStringLiteral("accepted")) {
        for (ai::AiVideoCandidateRecord& other : candidates) {
            if (other.reviewStatus == QStringLiteral("accepted") && other.id != candidateId) {
                other.reviewStatus = QStringLiteral("alternate");
            }
        }
        for (AiGenerationTaskDraft& otherTask : m_draft.aiGenerationTasks) {
            if (otherTask.operation != QStringLiteral("video_generate")
                || otherTask.id == taskId || otherTask.targetType != QStringLiteral("shot")
                || otherTask.targetId != shotId)
                continue;
            QJsonDocument otherDocument = QJsonDocument::fromJson(otherTask.candidateText.toUtf8());
            QList<ai::AiVideoCandidateRecord> otherCandidates;
            if (!otherDocument.isArray()
                || !ai::AiVideoTaskRecordCodec::decodeCandidates(otherDocument.array(),
                                                                 &otherCandidates, &error)) {
                setError(error.isEmpty() ? QStringLiteral("已有候选审核状态无效。") : error);
                m_draft = previousDraft;
                return false;
            }
            bool changed = false;
            for (ai::AiVideoCandidateRecord& other : otherCandidates) {
                if (other.reviewStatus == QStringLiteral("accepted") && other.id != candidateId) {
                    other.reviewStatus = QStringLiteral("alternate");
                    changed = true;
                }
            }
            if (changed) {
                otherTask.candidateText = QString::fromUtf8(QJsonDocument(
                    ai::AiVideoTaskRecordCodec::encodeCandidates(otherCandidates))
                                                              .toJson(QJsonDocument::Compact));
                otherTask.updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
                if (otherTask.status == QStringLiteral("accepted")) {
                    otherTask.status = QStringLiteral("succeeded");
                }
            }
        }
        task = findAiTask(taskId);
        candidate = std::find_if(candidates.begin(), candidates.end(),
            [&candidateId](const ai::AiVideoCandidateRecord& value) {
                return value.id == candidateId;
            });
    }
    candidate->reviewStatus = reviewStatus;
    task->candidateText = QString::fromUtf8(QJsonDocument(
        ai::AiVideoTaskRecordCodec::encodeCandidates(candidates))
                                                  .toJson(QJsonDocument::Compact));
    const bool allRejected = !candidates.isEmpty()
        && std::all_of(candidates.cbegin(), candidates.cend(), [](const auto& item) {
               return item.reviewStatus == QStringLiteral("rejected");
           });
    const bool hasAccepted = std::any_of(candidates.cbegin(), candidates.cend(), [](const auto& item) {
        return item.reviewStatus == QStringLiteral("accepted");
    });
    task->status = hasAccepted ? QStringLiteral("accepted")
                               : allRejected ? QStringLiteral("rejected")
                                             : QStringLiteral("succeeded");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately(&error)) {
        m_draft = previousDraft;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        setError(error);
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::setAiVideoCandidatePartialReference(const QString& taskId,
                                                            const QString& candidateId,
                                                            const QStringList& aspectKeys,
                                                            const QString& guidance)
{
    if (!ensureNoPackageTask()) return false;
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("video_generate")
        || task->targetType != QStringLiteral("shot")) {
        setError(QStringLiteral("视频候选任务无效。"));
        return false;
    }
    static const QSet<QString> allowedAspects{
        QStringLiteral("character"), QStringLiteral("costume"), QStringLiteral("action"),
        QStringLiteral("expression"), QStringLiteral("composition"), QStringLiteral("camera"),
        QStringLiteral("environment"), QStringLiteral("lighting"), QStringLiteral("color"),
        QStringLiteral("style")};
    QSet<QString> seenAspects;
    for (const QString& aspect : aspectKeys) {
        if (!allowedAspects.contains(aspect) || seenAspects.contains(aspect)) {
            setError(QStringLiteral("局部参考要素无效或重复。"));
            return false;
        }
        seenAspects.insert(aspect);
    }
    if (aspectKeys.size() > allowedAspects.size() || guidance.size() > 1000
        || (aspectKeys.isEmpty() && !guidance.trimmed().isEmpty())) {
        setError(QStringLiteral("请至少选择一个局部参考要素；补充说明最多 1000 字。"));
        return false;
    }

    QList<ai::AiVideoCandidateRecord> candidates;
    const QJsonDocument document = QJsonDocument::fromJson(task->candidateText.toUtf8());
    QString error;
    if (!document.isArray()
        || !ai::AiVideoTaskRecordCodec::decodeCandidates(document.array(), &candidates, &error)) {
        setError(error.isEmpty() ? QStringLiteral("视频候选记录无效。") : error);
        return false;
    }
    auto candidate = std::find_if(candidates.begin(), candidates.end(),
        [&candidateId](const ai::AiVideoCandidateRecord& value) { return value.id == candidateId; });
    if (candidate == candidates.end()
        || candidate->reviewStatus == QStringLiteral("rejected")) {
        setError(QStringLiteral("找不到可作为局部参考的视频候选。"));
        return false;
    }

    const ProjectDraft previousDraft = m_draft;
    if (aspectKeys.isEmpty()) {
        candidate->metadata.remove(QStringLiteral("partialReference"));
    } else {
        candidate->metadata.insert(QStringLiteral("partialReference"), QJsonObject{
            {QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("aspectKeys"), QJsonArray::fromStringList(aspectKeys)},
            {QStringLiteral("guidance"), guidance.trimmed()}});
        if (candidate->reviewStatus == QStringLiteral("pending_review")) {
            candidate->reviewStatus = QStringLiteral("alternate");
        }
    }
    task->candidateText = QString::fromUtf8(QJsonDocument(
        ai::AiVideoTaskRecordCodec::encodeCandidates(candidates))
                                                  .toJson(QJsonDocument::Compact));
    const bool hasAccepted = std::any_of(candidates.cbegin(), candidates.cend(), [](const auto& item) {
        return item.reviewStatus == QStringLiteral("accepted");
    });
    const bool allRejected = !candidates.isEmpty()
        && std::all_of(candidates.cbegin(), candidates.cend(), [](const auto& item) {
               return item.reviewStatus == QStringLiteral("rejected");
           });
    task->status = hasAccepted ? QStringLiteral("accepted")
                               : allRejected ? QStringLiteral("rejected")
                                             : QStringLiteral("succeeded");
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately(&error)) {
        m_draft = previousDraft;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        setError(error);
        return false;
    }
    clearError();
    return true;
}

bool ProjectController::setAiVideoCandidateContinuityReview(const QString& taskId,
                                                            const QString& candidateId,
                                                            const QString& reason)
{
    if (!ensureNoPackageTask()) return false;
    AiGenerationTaskDraft* task = findAiTask(taskId);
    if (!task || task->operation != QStringLiteral("video_generate")
        || task->targetType != QStringLiteral("shot")) {
        setError(QStringLiteral("视频候选任务无效。"));
        return false;
    }
    const QString trimmedReason = reason.trimmed();
    if (reason.size() > 2000 || (reason.size() > 0 && trimmedReason.isEmpty())) {
        setError(QStringLiteral("有意变化说明最多 2000 字，且不能只包含空白。"));
        return false;
    }

    QList<ai::AiVideoCandidateRecord> candidates;
    const QJsonDocument document = QJsonDocument::fromJson(task->candidateText.toUtf8());
    QString error;
    if (!document.isArray()
        || !ai::AiVideoTaskRecordCodec::decodeCandidates(document.array(), &candidates, &error)) {
        setError(error.isEmpty() ? QStringLiteral("视频候选记录无效。") : error);
        return false;
    }
    auto candidate = std::find_if(candidates.begin(), candidates.end(),
        [&candidateId](const ai::AiVideoCandidateRecord& value) { return value.id == candidateId; });
    if (candidate == candidates.end()
        || candidate->reviewStatus == QStringLiteral("rejected")
        || (!trimmedReason.isEmpty() && candidate->rightsStatus == QStringLiteral("unusable"))) {
        setError(QStringLiteral("找不到可审核的候选，或候选已拒绝/禁止使用。"));
        return false;
    }

    const ProjectDraft previousDraft = m_draft;
    if (trimmedReason.isEmpty()) {
        candidate->metadata.remove(QStringLiteral("continuityReview"));
    } else {
        candidate->metadata.insert(QStringLiteral("continuityReview"), QJsonObject{
            {QStringLiteral("schemaVersion"), 1},
            {QStringLiteral("status"), QStringLiteral("intentional_change")},
            {QStringLiteral("reason"), trimmedReason},
            {QStringLiteral("reviewedAt"),
             QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}});
    }
    task->candidateText = QString::fromUtf8(QJsonDocument(
        ai::AiVideoTaskRecordCodec::encodeCandidates(candidates))
                                                  .toJson(QJsonDocument::Compact));
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately(&error)) {
        m_draft = previousDraft;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        setError(error);
        return false;
    }
    clearError();
    return true;
}

} // namespace sceneforge::project
