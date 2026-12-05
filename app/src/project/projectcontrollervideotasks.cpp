#include "projectcontroller.h"

#include "../ai/aivideotaskrecordcodec.h"

#include <QDateTime>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>

namespace sceneforge::project {
using ai::AiVideoTaskMetadata;
using ai::AiVideoTaskRecordCodec;

// 父批次与所有镜头子任务在单次作品保存中创建，避免留下缺子项的半批次。
QVariantList ProjectController::prepareAiVideoTaskBatch(const QVariantList& taskValues)
{
    if (!hasOpenProject() || taskValues.size() < 2 || taskValues.size() > 65) {
        setError(QStringLiteral("视频批次必须包含一个父任务和 1–64 个镜头子任务。"));
        return {};
    }
    if (!ensureNoPackageTask()) return {};

    const QVariantMap parentValues = taskValues.first().toMap();
    const QString parentId = parentValues.value(QStringLiteral("taskId")).toString();
    if (QUuid::fromString(parentId).isNull()) {
        setError(QStringLiteral("视频父批次必须使用有效的稳定任务身份。"));
        return {};
    }
    QStringList childIds;
    QSet<QString> uniqueIds{parentId};
    for (qsizetype index = 1; index < taskValues.size(); ++index) {
        const QString childId = taskValues.at(index).toMap()
                                    .value(QStringLiteral("taskId")).toString();
        if (QUuid::fromString(childId).isNull() || uniqueIds.contains(childId)) {
            setError(QStringLiteral("视频批次包含重复或无效的子任务身份。"));
            return {};
        }
        childIds.append(childId);
        uniqueIds.insert(childId);
    }

    QList<AiGenerationTaskDraft> tasks;
    tasks.reserve(taskValues.size());
    const QString createdAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    const QString currentProjectId = m_repository.currentProject().id;
    QString owningEpisodeId;
    QString batchId;
    for (qsizetype index = 0; index < taskValues.size(); ++index) {
        const QVariantMap values = taskValues.at(index).toMap();
        AiGenerationTaskDraft task;
        task.id = values.value(QStringLiteral("taskId")).toString();
        task.operation = values.value(QStringLiteral("operation")).toString();
        task.targetType = values.value(QStringLiteral("targetType")).toString();
        task.targetId = values.value(QStringLiteral("targetId")).toString();
        task.targetTitle = values.value(QStringLiteral("targetTitle")).toString().trimmed();
        task.serviceId = values.value(QStringLiteral("serviceId")).toString();
        task.serviceName = values.value(QStringLiteral("serviceName")).toString().trimmed();
        task.endpoint = values.value(QStringLiteral("endpoint")).toString();
        task.model = values.value(QStringLiteral("model")).toString().trimmed();
        task.contextManifestJson = values.value(QStringLiteral("contextManifestJson")).toString();
        task.systemInstruction = values.value(QStringLiteral("systemInstruction")).toString();
        task.requestText = values.value(QStringLiteral("requestText")).toString();
        task.status = QStringLiteral("awaiting_confirmation");
        task.createdAt = createdAt;
        task.updatedAt = createdAt;
        task.candidateText = QStringLiteral("[]");

        QJsonParseError manifestError;
        const QJsonDocument manifestDocument = QJsonDocument::fromJson(
            task.contextManifestJson.toUtf8(), &manifestError);
        const QJsonObject manifest = manifestDocument.object();
        AiVideoTaskMetadata metadata;
        QString taskError;
        if (task.operation != QStringLiteral("video_generate")
            || task.serviceId.isEmpty() || task.serviceName.isEmpty() || task.endpoint.isEmpty()
            || task.model.isEmpty() || task.requestText.trimmed().isEmpty()
            || task.requestText.size() > 100000 || task.systemInstruction.size() > 32000
            || manifestError.error != QJsonParseError::NoError || !manifestDocument.isObject()
            || manifestDocument.toJson().size() > 1000000
            || !AiVideoTaskRecordCodec::decodeTaskMetadata(
                manifest.value(QStringLiteral("videoTask")).toObject(),
                task.targetType, task.targetId, &metadata, &taskError)) {
            setError(taskError.isEmpty()
                         ? QStringLiteral("视频批次包含不完整或无效的任务快照。") : taskError);
            return {};
        }
        const bool parentTask = index == 0;
        if (parentTask) batchId = metadata.batchId;
        if ((parentTask && (task.targetType != QStringLiteral("episode")
                            || metadata.kind != QStringLiteral("batch")
                            || batchId.isEmpty()))
            || (!parentTask && (task.targetType != QStringLiteral("shot")
                                || metadata.kind != QStringLiteral("shot")
                                || metadata.batchId != batchId
                                || metadata.parentTaskId != parentId))) {
            setError(QStringLiteral("父批次与镜头子任务之间的身份关系无效。"));
            return {};
        }
        if (parentTask) {
            owningEpisodeId = task.targetId;
            if (metadata.childTaskIds.size() != childIds.size()) {
                setError(QStringLiteral("父批次的子任务清单数量不匹配。"));
                return {};
            }
            for (qsizetype childIndex = 0; childIndex < childIds.size(); ++childIndex) {
                if (metadata.childTaskIds.at(childIndex) != childIds.at(childIndex)) {
                    setError(QStringLiteral("父批次的子任务稳定身份不匹配。"));
                    return {};
                }
            }
            const QVariantMap episodeContext = aiContextSnapshot(
                QStringLiteral("episode"), task.targetId, false, false, false);
            if (!episodeContext.value(QStringLiteral("valid")).toBool()
                || manifest.value(QStringLiteral("projectId")).toString() != currentProjectId
                || manifest.value(QStringLiteral("episodeId")).toString() != task.targetId) {
                setError(QStringLiteral("视频批次对应的作品或剧集已变化。"));
                return {};
            }
        } else {
            const QVariantMap shotContext = aiStoryboardTargetSnapshot(
                QStringLiteral("shot"), task.targetId);
            if (!shotContext.value(QStringLiteral("valid")).toBool()
                || manifest.value(QStringLiteral("projectId")).toString() != currentProjectId
                || manifest.value(QStringLiteral("episodeId")).toString() != owningEpisodeId
                || uniqueIds.contains(task.targetId)) {
                setError(QStringLiteral("视频子任务镜头身份、剧集归属或任务目标重复。"));
                return {};
            }
            uniqueIds.insert(task.targetId);
        }
        if (task.targetTitle.isEmpty()) {
            task.targetTitle = manifest.value(QStringLiteral("targetTitle")).toString();
        }
        tasks.append(task);
    }

    const ProjectDraft previousDraft = m_draft;
    for (const AiGenerationTaskDraft& task : tasks) m_draft.aiGenerationTasks.prepend(task);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    QString error;
    if (!persistDraftImmediately(&error)) {
        m_draft = previousDraft;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        setError(error);
        return {};
    }
    QVariantList ids;
    ids.reserve(tasks.size());
    for (const AiGenerationTaskDraft& task : tasks) ids.append(task.id);
    clearError();
    return ids;
}

bool ProjectController::updateAiVideoBatchStatus(const QString& batchTaskId,
                                                 const QString& status,
                                                 const QString& message)
{
    AiGenerationTaskDraft* task = findAiTask(batchTaskId);
    if (task == nullptr || task->operation != QStringLiteral("video_generate")
        || (status != QStringLiteral("running") && status != QStringLiteral("succeeded")
            && status != QStringLiteral("partial_success") && status != QStringLiteral("failed")
            && status != QStringLiteral("cancelled"))) {
        setError(QStringLiteral("视频批次或目标状态无效。"));
        return false;
    }
    const QJsonObject manifest = QJsonDocument::fromJson(
        task->contextManifestJson.toUtf8()).object();
    AiVideoTaskMetadata metadata;
    QString metadataError;
    if (!AiVideoTaskRecordCodec::decodeTaskMetadata(
            manifest.value(QStringLiteral("videoTask")).toObject(),
            task->targetType, task->targetId, &metadata, &metadataError)
        || metadata.kind != QStringLiteral("batch")) {
        setError(metadataError.isEmpty() ? QStringLiteral("目标不是有效的视频批次。")
                                         : metadataError);
        return false;
    }
    const bool awaiting = task->status == QStringLiteral("awaiting_confirmation");
    const bool running = task->status == QStringLiteral("running");
    const bool validTransition = (awaiting && (status == QStringLiteral("running")
                                               || status == QStringLiteral("cancelled")))
                                || (running && (status == QStringLiteral("running")
                                                || status == QStringLiteral("succeeded")
                                                || status == QStringLiteral("partial_success")
                                                || status == QStringLiteral("failed")
                                                || status == QStringLiteral("cancelled")));
    if (!validTransition) {
        setError(QStringLiteral("视频批次状态已变化，不能应用此状态转换。"));
        return false;
    }
    const AiGenerationTaskDraft previous = *task;
    task->status = status;
    task->errorCategory = (status == QStringLiteral("failed")
                           || status == QStringLiteral("partial_success"))
                              ? QStringLiteral("batch_incomplete")
                              : QString();
    task->errorMessage = message.left(16000);
    task->updatedAt = QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs);
    emit aiGenerationTasksChanged();
    markDraftChanged();
    if (!persistDraftImmediately()) {
        task = findAiTask(batchTaskId);
        if (task) *task = previous;
        emit aiGenerationTasksChanged();
        emit draftChanged();
        return false;
    }
    clearError();
    return true;
}

} // 命名空间 sceneforge::project
