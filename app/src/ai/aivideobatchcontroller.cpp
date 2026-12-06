#include "aivideogenerationcontroller.h"

#include "aivideotaskrecordcodec.h"
#include "../project/projectcontroller.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QUuid>

namespace sceneforge::ai {

// 先在内存构建全部子项，任一预检失败时不留下半批次，也不发出网络请求。
QVariantMap AiVideoGenerationController::prepareBatch(const QString& sceneId,
                                                      const QString& profileId,
                                                      const QVariantMap& commonInputs,
                                                      const QVariantMap& shotOverrides,
                                                      bool storyboardConfirmed)
{
    if (!m_projectController || !storyboardConfirmed || sceneId.isEmpty()) {
        setError(QStringLiteral("请选择场次并确认分镜和本次批量生成条件。"));
        return {};
    }
    static const QSet<QString> allowedOverrideFields{
        QStringLiteral("prompt"), QStringLiteral("negativePrompt"),
        QStringLiteral("preserveElements"), QStringLiteral("avoidElements"),
        QStringLiteral("preferredReferenceElements"), QStringLiteral("subject"),
        QStringLiteral("continuityIntent"), QStringLiteral("continuityChangeNote"),
        QStringLiteral("action"), QStringLiteral("expression"),
        QStringLiteral("environment"), QStringLiteral("framing"),
        QStringLiteral("cameraAngle"), QStringLiteral("cameraMovement"), QStringLiteral("emotion"),
        QStringLiteral("pace"), QStringLiteral("visualStyle"), QStringLiteral("visualType"),
        QStringLiteral("motionElements"), QStringLiteral("stillElements"),
        QStringLiteral("aspectRatio"), QStringLiteral("resolution"),
        QStringLiteral("desiredDurationSeconds"), QStringLiteral("candidateCount"),
        QStringLiteral("referenceAssetIds"), QStringLiteral("dynamicComicFrames")};
    const QString batchId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString parentId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const QString episodeId = m_projectController->currentEpisodeId();
    QVariantList childValues;
    QVariantList previews;
    QVariantList selectedSources;
    QVariantList selectedReferences;
    QSet<QString> sourceIds;
    QSet<QString> referenceIds;
    QStringList childIds;
    QStringList unknowns;
    QStringList warnings;
    QStringList constraints;
    QStringList adjustments;
    int candidateCount = 0;
    bool adaptersAvailable = true;
    for (const QVariant& value : m_projectController->shots()) {
        const QVariantMap shot = value.toMap();
        if (shot.value(QStringLiteral("sceneId")).toString() != sceneId) continue;
        if (shot.value(QStringLiteral("contentStatus")).toString()
            != QStringLiteral("confirmed")) {
            setError(QStringLiteral("镜头“%1”尚未确认；请先完成分镜审核，再准备批量生成。")
                         .arg(shot.value(QStringLiteral("title")).toString()));
            return {};
        }
        const QString shotId = shot.value(QStringLiteral("id")).toString();
        QVariantMap inputs = commonInputs;
        const QVariantMap overrides = shotOverrides.value(shotId).toMap();
        for (auto it = overrides.cbegin(); it != overrides.cend(); ++it) {
            if (!allowedOverrideFields.contains(it.key())) {
                setError(QStringLiteral("逐镜头覆盖含不支持的字段：%1").arg(it.key()));
                return {};
            }
            inputs.insert(it.key(), it.value());
        }
        if (inputs.value(QStringLiteral("prompt")).toString().trimmed().isEmpty()) {
            inputs.insert(QStringLiteral("prompt"), shot.value(QStringLiteral("description")));
        }
        QVariantMap preview = buildPreparedTask(shotId, profileId, inputs);
        if (!preview.value(QStringLiteral("valid")).toBool()) {
            setError(shot.value(QStringLiteral("title")).toString() + QStringLiteral("：")
                     + m_errorMessage);
            preview.insert(QStringLiteral("valid"), false);
            preview.insert(QStringLiteral("error"), m_errorMessage);
            preview.insert(QStringLiteral("targetTitle"), shot.value(QStringLiteral("title")));
            return preview;
        }
        QVariantMap task = preview.take(QStringLiteral("taskValues")).toMap();
        const QString id = QUuid::createUuid().toString(QUuid::WithoutBraces);
        QJsonObject manifest = QJsonDocument::fromJson(
            task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
        manifest.insert(QStringLiteral("videoTask"), AiVideoTaskRecordCodec::encodeTaskMetadata({
            1, QStringLiteral("shot"), batchId, parentId, shotId, {}}));
        QJsonObject request = manifest.value(QStringLiteral("request")).toObject();
        request.insert(QStringLiteral("batchId"), batchId);
        manifest.insert(QStringLiteral("request"), request);
        task.insert(QStringLiteral("contextManifestJson"), QString::fromUtf8(
            QJsonDocument(manifest).toJson(QJsonDocument::Compact)));
        task.insert(QStringLiteral("taskId"), id);
        childValues.append(task);
        childIds.append(id);
        preview.insert(QStringLiteral("taskId"), id);
        preview.insert(QStringLiteral("shotId"), shotId);
        preview.insert(QStringLiteral("title"), shot.value(QStringLiteral("title")));
        previews.append(preview);
        for (const QVariant& sourceValue : preview.value(QStringLiteral("sources")).toList()) {
            const QVariantMap source = sourceValue.toMap();
            const QString id = source.value(QStringLiteral("type")).toString()
                + QLatin1Char(':') + source.value(QStringLiteral("id")).toString();
            if (sourceIds.contains(id)) continue;
            sourceIds.insert(id);
            selectedSources.append(QVariantMap{
                {QStringLiteral("type"), source.value(QStringLiteral("type"))},
                {QStringLiteral("id"), source.value(QStringLiteral("id"))},
                {QStringLiteral("title"), source.value(QStringLiteral("title"))}});
        }
        for (const QVariant& referenceValue : preview.value(QStringLiteral("references")).toList()) {
            const QVariantMap reference = referenceValue.toMap();
            const QString id = reference.value(QStringLiteral("id")).toString();
            if (referenceIds.contains(id)) continue;
            referenceIds.insert(id);
            selectedReferences.append(reference);
        }
        const QVariantMap checks = preview.value(QStringLiteral("preflight")).toMap();
        unknowns.append(checks.value(QStringLiteral("unknowns")).toStringList());
        warnings.append(checks.value(QStringLiteral("warnings")).toStringList());
        constraints.append(checks.value(QStringLiteral("constraints")).toStringList());
        adjustments.append(checks.value(QStringLiteral("adjustments")).toStringList());
        candidateCount += checks.value(QStringLiteral("candidateCount")).toInt();
        adaptersAvailable = adaptersAvailable
            && checks.value(QStringLiteral("adapterAvailable")).toBool();
    }
    if (childValues.isEmpty() || childValues.size() > 64) {
        setError(QStringLiteral("场次必须包含 1–64 个镜头；请拆分较大的场次后再准备。"));
        return {};
    }
    // 覆盖项必须属于本批次，避免拼错身份后悄悄忽略用户的逐镜头要求。
    for (auto it = shotOverrides.cbegin(); it != shotOverrides.cend(); ++it) {
        bool found = false;
        for (const QVariant& preview : previews) {
            if (preview.toMap().value(QStringLiteral("shotId")).toString() == it.key()) found = true;
        }
        if (!found || !it.value().canConvert<QVariantMap>()) {
            setError(QStringLiteral("逐镜头覆盖项包含不属于当前场次的身份或无效内容。"));
            return {};
        }
    }
    QVariantMap parentValues = childValues.first().toMap();
    const QJsonObject manifest{
        {QStringLiteral("projectId"), m_projectController->currentProjectId()},
        {QStringLiteral("episodeId"), episodeId}, {QStringLiteral("sceneId"), sceneId},
        {QStringLiteral("storyboardConfirmed"), true},
        {QStringLiteral("videoTask"), AiVideoTaskRecordCodec::encodeTaskMetadata({
            1, QStringLiteral("batch"), batchId, {}, {}, childIds})}};
    parentValues.insert(QStringLiteral("taskId"), parentId);
    parentValues.insert(QStringLiteral("targetType"), QStringLiteral("episode"));
    parentValues.insert(QStringLiteral("targetId"), episodeId);
    parentValues.insert(QStringLiteral("targetTitle"), QStringLiteral("场次视频批次"));
    parentValues.insert(QStringLiteral("requestText"),
        QStringLiteral("已确认分镜和生成条件，共 %1 个镜头；候选逐项审核。有效输入详见各子任务。")
            .arg(childValues.size()));
    parentValues.insert(QStringLiteral("contextManifestJson"), QString::fromUtf8(
        QJsonDocument(manifest).toJson(QJsonDocument::Compact)));
    QVariantList values{parentValues};
    values.append(childValues);
    if (m_projectController->prepareAiVideoTaskBatch(values).size() != values.size()) {
        setError(m_projectController->errorMessage());
        return {};
    }
    unknowns.removeDuplicates();
    warnings.removeDuplicates();
    constraints.removeDuplicates();
    adjustments.removeDuplicates();
    const QVariantMap firstTask = childValues.first().toMap();
    const QJsonObject firstManifest = QJsonDocument::fromJson(
        firstTask.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    m_preparedTaskId = parentId;
    m_preflight = {{QStringLiteral("valid"), true},
        {QStringLiteral("adapterAvailable"), adaptersAvailable},
        {QStringLiteral("unknowns"), unknowns}, {QStringLiteral("warnings"), warnings},
        {QStringLiteral("constraints"), constraints},
        {QStringLiteral("adjustments"), adjustments},
        {QStringLiteral("candidateCount"), candidateCount},
        {QStringLiteral("service"), firstTask.value(QStringLiteral("serviceName"))},
        {QStringLiteral("model"), firstTask.value(QStringLiteral("model"))},
        {QStringLiteral("networkScope"),
            firstManifest.value(QStringLiteral("networkScope")).toString()},
        {QStringLiteral("dataHandlingNote"),
            firstManifest.value(QStringLiteral("dataHandlingNote")).toString()},
        {QStringLiteral("constraintsSource"), firstManifest.value(QStringLiteral("serviceConstraints"))
            .toObject().value(QStringLiteral("source"))},
        {QStringLiteral("referenceCount"), selectedReferences.size()}};
    setError({});
    setStatus(QStringLiteral("已准备 %1 个镜头；确认发送后依次执行，不会自动接受候选。")
                  .arg(childValues.size()));
    emit stateChanged();
    return {{QStringLiteral("valid"), true}, {QStringLiteral("taskId"), parentId},
        {QStringLiteral("children"), previews}, {QStringLiteral("preflight"), m_preflight},
        {QStringLiteral("sources"), selectedSources},
        {QStringLiteral("references"), selectedReferences}};
}

void AiVideoGenerationController::dispatchNextBatchChild(const QString& batchTaskId)
{
    if (!m_projectController || !m_batchQueues.contains(batchTaskId)
        || m_activeBatchChildren.contains(batchTaskId) || !m_workers.isEmpty()) return;
    if (m_projectController->aiTask(batchTaskId).value(QStringLiteral("status")).toString()
        != QStringLiteral("running")) {
        m_batchQueues.remove(batchTaskId);
        return;
    }
    while (m_batchQueues.contains(batchTaskId) && !m_batchQueues.value(batchTaskId).isEmpty()) {
        const QString childId = m_batchQueues[batchTaskId].takeFirst();
        if (m_projectController->aiTask(childId).value(QStringLiteral("status")).toString()
            != QStringLiteral("awaiting_confirmation")) continue;
        if (submitPreparedTask(childId)) {
            m_activeBatchChildren.insert(batchTaskId, childId);
            return;
        }
        const QString failure = m_errorMessage;
        if (!m_projectController->setAiTaskRunning(childId)
            || !m_projectController->failAiTask(childId, QStringLiteral("preflight_failed"), failure)) {
            // 存储错误时停止调度；不能继续对后续镜头产生费用。
            m_batchQueues.remove(batchTaskId);
            setError(m_projectController->errorMessage());
            emit stateChanged();
            return;
        }
        refreshBatchStatusForChild(childId);
    }
    m_batchQueues.remove(batchTaskId);
    emit stateChanged();
}

} // 命名空间 sceneforge::ai
