#include "aivideogenerationcontroller.h"

#include "aisettingscontroller.h"
#include "aiserviceprofile.h"
#include "aivideotaskrecordcodec.h"
#include "../project/projectcontroller.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMetaObject>
#include <QPointer>
#include <QThread>
#include <QTimer>
#include <QUuid>

#include <algorithm>

namespace sceneforge::ai {
namespace {

QString buildRequestText(const AiVideoGenerationRequest& request)
{
    QStringList lines{
        QStringLiteral("用户确认的视频生成要求："), request.prompt.trimmed()};
    const auto add = [&lines](const QString& label, const QString& value) {
        if (!value.trimmed().isEmpty()) lines.append(label + QStringLiteral("：") + value.trimmed());
    };
    if (request.continuityIntent == QStringLiteral("intentional_change")) {
        lines.append(QStringLiteral("连续性意图：有意改变已确认设定"));
        add(QStringLiteral("有意变化说明"), request.continuityChangeNote);
    } else {
        lines.append(QStringLiteral("连续性意图：沿用已确认设定"));
    }
    add(QStringLiteral("不希望出现"), request.negativePrompt);
    add(QStringLiteral("保留内容"), request.preserveElements);
    add(QStringLiteral("避免内容"), request.avoidElements);
    add(QStringLiteral("优先参考"), request.preferredReferenceIds);
    add(QStringLiteral("主体"), request.subject);
    add(QStringLiteral("动作"), request.action);
    add(QStringLiteral("表情"), request.expression);
    add(QStringLiteral("环境"), request.environment);
    add(QStringLiteral("景别与构图"), request.framing);
    add(QStringLiteral("机位"), request.cameraAngle);
    add(QStringLiteral("镜头运动"), request.cameraMovement);
    add(QStringLiteral("情绪"), request.emotion);
    add(QStringLiteral("节奏"), request.pace);
    add(QStringLiteral("视觉风格"), request.visualStyle);
    add(QStringLiteral("需要运动的元素"), request.motionElements);
    add(QStringLiteral("保持静止的元素"), request.stillElements);
    if (!request.dynamicComicFrames.isEmpty()) {
        lines.append(QStringLiteral("动态漫画画格序列（按顺序）："));
        int frameNumber = 0;
        for (const QVariant& value : request.dynamicComicFrames) {
            const QVariantMap frame = value.toMap();
            lines.append(QStringLiteral("画格 %1 · %2 秒 · 参考画格：%3 · 运动：%4 · 静止：%5 · 台词：%6")
                .arg(++frameNumber)
                .arg(frame.value(QStringLiteral("durationSeconds")).toInt())
                .arg(frame.value(QStringLiteral("referenceAssetTitle")).toString().trimmed()
                         .isEmpty() ? QStringLiteral("未指定")
                                    : frame.value(QStringLiteral("referenceAssetTitle")).toString().trimmed())
                .arg(frame.value(QStringLiteral("motionElements")).toString().trimmed())
                .arg(frame.value(QStringLiteral("stillElements")).toString().trimmed())
                .arg(frame.value(QStringLiteral("dialogue")).toString().trimmed()));
        }
    }
    add(QStringLiteral("画幅"), request.aspectRatio);
    add(QStringLiteral("分辨率"), request.resolution);
    if (request.desiredDurationSeconds > 0) {
        add(QStringLiteral("目标时长（秒）"), QString::number(request.desiredDurationSeconds));
    }
    add(QStringLiteral("视觉类型"), request.visualType);
    const QJsonArray context = QJsonArray::fromVariantList(
        request.contextManifest.value(QStringLiteral("selectedContext")).toList());
    lines.append(QStringLiteral("所选作品上下文：")
                 + QString::fromUtf8(QJsonDocument(context).toJson(QJsonDocument::Compact)));
    lines.append(QStringLiteral("参考素材身份：")
                 + QString::fromUtf8(QJsonDocument::fromVariant(
                     request.contextManifest.value(QStringLiteral("references")))
                         .toJson(QJsonDocument::Compact)));
    return lines.join(QLatin1Char('\n'));
}

QVariantMap requestMap(const AiVideoGenerationRequest& request)
{
    return {{QStringLiteral("batchId"), request.batchId},
        {QStringLiteral("projectId"), request.projectId},
        {QStringLiteral("episodeId"), request.episodeId},
        {QStringLiteral("sceneId"), request.sceneId},
        {QStringLiteral("shotId"), request.shotId},
        {QStringLiteral("visualType"), request.visualType},
        {QStringLiteral("prompt"), request.prompt},
        {QStringLiteral("continuityIntent"), request.continuityIntent},
        {QStringLiteral("continuityChangeNote"), request.continuityChangeNote},
        {QStringLiteral("negativePrompt"), request.negativePrompt},
        {QStringLiteral("preserveElements"), request.preserveElements},
        {QStringLiteral("avoidElements"), request.avoidElements},
        {QStringLiteral("preferredReferenceIds"), request.preferredReferenceIds},
        {QStringLiteral("subject"), request.subject}, {QStringLiteral("action"), request.action},
        {QStringLiteral("expression"), request.expression}, {QStringLiteral("environment"), request.environment},
        {QStringLiteral("framing"), request.framing},
        {QStringLiteral("cameraAngle"), request.cameraAngle},
        {QStringLiteral("cameraMovement"), request.cameraMovement},
        {QStringLiteral("emotion"), request.emotion}, {QStringLiteral("pace"), request.pace},
        {QStringLiteral("visualStyle"), request.visualStyle},
        {QStringLiteral("motionElements"), request.motionElements},
        {QStringLiteral("stillElements"), request.stillElements},
        {QStringLiteral("dynamicComicFrames"), request.dynamicComicFrames},
        {QStringLiteral("aspectRatio"), request.aspectRatio},
        {QStringLiteral("resolution"), request.resolution},
        {QStringLiteral("desiredDurationSeconds"), request.desiredDurationSeconds},
        {QStringLiteral("candidateCount"), request.candidateCount}};
}

AiVideoGenerationRequest decodeRequest(const QVariantMap& value,
                                       const QVariantMap& context)
{
    AiVideoGenerationRequest request;
    request.batchId = value.value(QStringLiteral("batchId")).toString();
    request.projectId = value.value(QStringLiteral("projectId")).toString();
    request.episodeId = value.value(QStringLiteral("episodeId")).toString();
    request.sceneId = value.value(QStringLiteral("sceneId")).toString();
    request.shotId = value.value(QStringLiteral("shotId")).toString();
    request.visualType = value.value(QStringLiteral("visualType")).toString();
    request.prompt = value.value(QStringLiteral("prompt")).toString();
    request.continuityIntent = value.value(QStringLiteral("continuityIntent"),
        QStringLiteral("maintain")).toString();
    request.continuityChangeNote = value.value(QStringLiteral("continuityChangeNote")).toString();
    request.negativePrompt = value.value(QStringLiteral("negativePrompt")).toString();
    request.preserveElements = value.value(QStringLiteral("preserveElements")).toString();
    request.avoidElements = value.value(QStringLiteral("avoidElements")).toString();
    request.preferredReferenceIds = value.value(QStringLiteral("preferredReferenceIds")).toString();
    request.subject = value.value(QStringLiteral("subject")).toString();
    request.action = value.value(QStringLiteral("action")).toString();
    request.expression = value.value(QStringLiteral("expression")).toString();
    request.environment = value.value(QStringLiteral("environment")).toString();
    request.framing = value.value(QStringLiteral("framing")).toString();
    request.cameraAngle = value.value(QStringLiteral("cameraAngle")).toString();
    request.cameraMovement = value.value(QStringLiteral("cameraMovement")).toString();
    request.emotion = value.value(QStringLiteral("emotion")).toString();
    request.pace = value.value(QStringLiteral("pace")).toString();
    request.visualStyle = value.value(QStringLiteral("visualStyle")).toString();
    request.motionElements = value.value(QStringLiteral("motionElements")).toString();
    request.stillElements = value.value(QStringLiteral("stillElements")).toString();
    request.dynamicComicFrames = value.value(QStringLiteral("dynamicComicFrames")).toList();
    request.aspectRatio = value.value(QStringLiteral("aspectRatio")).toString();
    request.resolution = value.value(QStringLiteral("resolution")).toString();
    request.desiredDurationSeconds = value.value(QStringLiteral("desiredDurationSeconds")).toInt();
    request.candidateCount = value.value(QStringLiteral("candidateCount"), 1).toInt();
    request.contextManifest = context;
    return request;
}

QString profileFingerprint(const AiServiceProfile& profile)
{
    return profile.authorizationFingerprint();
}

QString safeAdapterError(QString message, const QString& secret)
{
    if (!secret.isEmpty()) message.replace(secret, QStringLiteral("[凭据已隐藏]"));
    return message.left(4000);
}

QString serviceErrorWithAdvice(const QString& category, const QString& safeMessage)
{
    const QString normalized = safeMessage.toCaseFolded();
    QString advice;
    if (normalized.contains(QStringLiteral("429"))
        || normalized.contains(QStringLiteral("rate limit"))
        || normalized.contains(QStringLiteral("too many requests"))
        || safeMessage.contains(QStringLiteral("限流"))) {
        advice = QStringLiteral("服务可能正在限流；等待一段时间后再试，或选择其他可用服务。重复发送前先检查服务端任务状态。");
    } else if (normalized.contains(QStringLiteral("quota"))
               || normalized.contains(QStringLiteral("credit"))
               || normalized.contains(QStringLiteral("balance"))
               || normalized.contains(QStringLiteral("billing"))
               || safeMessage.contains(QStringLiteral("额度"))
               || safeMessage.contains(QStringLiteral("余额"))) {
        advice = QStringLiteral("请先核对服务账户的可用额度和计费状态；额度未确认前不要重复提交。");
    } else if (normalized.contains(QStringLiteral("policy"))
               || normalized.contains(QStringLiteral("moderation"))
               || normalized.contains(QStringLiteral("safety"))
               || safeMessage.contains(QStringLiteral("内容策略"))
               || safeMessage.contains(QStringLiteral("安全审核"))) {
        advice = QStringLiteral("请检查生成描述和参考素材是否触发服务内容规则，修改后重新预览并由你确认。");
    } else if (normalized.contains(QStringLiteral("invalid"))
               || normalized.contains(QStringLiteral("unsupported"))
               || normalized.contains(QStringLiteral("out of range"))
               || safeMessage.contains(QStringLiteral("不支持"))
               || safeMessage.contains(QStringLiteral("超出范围"))) {
        advice = QStringLiteral("请复核服务支持的画幅、时长、分辨率、参考类型和输入长度，再修改预览。");
    } else if (category == QStringLiteral("timeout") || category == QStringLiteral("poll_failed")
               || normalized.contains(QStringLiteral("timeout"))
               || normalized.contains(QStringLiteral("timed out"))
               || normalized.contains(QStringLiteral("network"))
               || normalized.contains(QStringLiteral("connection"))
               || safeMessage.contains(QStringLiteral("网络"))
               || safeMessage.contains(QStringLiteral("连接"))) {
        advice = QStringLiteral("请检查网络和服务端任务状态；连接中断不代表服务没有处理请求。确认前不要重复提交。");
    } else {
        advice = QStringLiteral("请检查服务状态、任务状态和本次服务限制；确认请求未被处理后再重试，或改用其他可用服务。");
    }
    return (safeMessage.isEmpty() ? QStringLiteral("视频服务未能完成此任务。") : safeMessage)
        + QStringLiteral("\n建议：") + advice;
}

} // 命名空间

AiVideoGenerationController::AiVideoGenerationController(
    project::ProjectController* projectController,
    AiSettingsController* settingsController,
    AiCredentialStore* credentialStore,
    AdapterFactory adapterFactory,
    QObject* parent)
    : QObject(parent), m_projectController(projectController),
      m_settingsController(settingsController), m_credentialStore(credentialStore),
      m_adapterFactory(std::move(adapterFactory))
{
}

AiVideoGenerationController::~AiVideoGenerationController()
{
    const auto workers = m_workers;
    for (auto it = m_cancelFlags.begin(); it != m_cancelFlags.end(); ++it) {
        it.value()->store(true, std::memory_order_relaxed);
    }
    for (QThread* worker : workers) {
        if (worker != nullptr) {
            worker->wait();
            delete worker;
        }
    }
}

QString AiVideoGenerationController::preparedTaskId() const { return m_preparedTaskId; }
bool AiVideoGenerationController::busy() const
{
    return !m_workers.isEmpty() || !m_batchQueues.isEmpty();
}
QString AiVideoGenerationController::errorMessage() const { return m_errorMessage; }
QString AiVideoGenerationController::statusMessage() const { return m_statusMessage; }
QVariantMap AiVideoGenerationController::preflight() const { return m_preflight; }

QVariantMap AiVideoGenerationController::prepareTask(const QString& shotId,
                                                      const QString& profileId,
                                                      const QVariantMap& inputs)
{
    QVariantMap result = buildPreparedTask(shotId, profileId, inputs);
    if (!result.value(QStringLiteral("valid")).toBool()) return result;
    const QString taskId = m_projectController->prepareAiTask(
        result.take(QStringLiteral("taskValues")).toMap());
    if (taskId.isEmpty()) { setError(m_projectController->errorMessage()); return {}; }
    result.insert(QStringLiteral("taskId"), taskId);
    m_preparedTaskId = taskId;
    setError({});
    setStatus(QStringLiteral("已生成视频发送预览；确认前不会发送。服务限制和费用的未知项已列出。"));
    emit stateChanged();
    return result;
}

QVariantMap AiVideoGenerationController::buildPreparedTask(const QString& shotId,
                                                           const QString& profileId,
                                                           const QVariantMap& inputs)
{
    if (!m_projectController || !m_settingsController || !m_credentialStore) {
        setError(QStringLiteral("视频生成所需的作品、服务设置或凭据库不可用。"));
        return {};
    }
    if (!inputs.value(QStringLiteral("contextOptions")).canConvert<QVariantMap>()) {
        setError(QStringLiteral("本次任务缺少已确认的上下文选择。"));
        return {};
    }
    const QVariantMap profileValues = findProfile(profileId);
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(profileValues);
    QString profileError;
    if (profileValues.isEmpty() || !profile.isValid(&profileError)
        || profile.capability != QStringLiteral("video")) {
        setError(profileError.isEmpty() ? QStringLiteral("请选择有效的视频服务配置。") : profileError);
        return {};
    }
    QVariantMap contextOptions = inputs.value(QStringLiteral("contextOptions")).toMap();
    const QStringList selectedReferenceIds = inputs.value(QStringLiteral("referenceAssetIds")).toStringList();
    contextOptions.insert(QStringLiteral("referenceAssetIds"), selectedReferenceIds);
    const QVariantMap snapshot = m_projectController->videoGenerationSnapshot(shotId, contextOptions);
    if (!snapshot.value(QStringLiteral("valid")).toBool()) {
        setError(snapshot.value(QStringLiteral("error")).toString());
        return {};
    }

    QString referencesError;
    const QList<AiVideoReference> references = m_projectController->videoGenerationReferences(
        selectedReferenceIds, &referencesError);
    if (!referencesError.isEmpty()) {
        setError(referencesError);
        return {};
    }
    AiVideoGenerationRequest request;
    request.batchId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    request.projectId = m_projectController->currentProjectId();
    request.episodeId = snapshot.value(QStringLiteral("baseline")).toMap()
                             .value(QStringLiteral("episodeId")).toString();
    request.sceneId = snapshot.value(QStringLiteral("baseline")).toMap()
                          .value(QStringLiteral("sceneId")).toString();
    request.shotId = shotId;
    request.visualType = inputs.value(QStringLiteral("visualType"),
                                      QStringLiteral("live_action")).toString();
    request.prompt = inputs.value(QStringLiteral("prompt")).toString();
    request.continuityIntent = inputs.value(QStringLiteral("continuityIntent"),
        QStringLiteral("maintain")).toString();
    request.continuityChangeNote = inputs.value(QStringLiteral("continuityChangeNote")).toString();
    request.negativePrompt = inputs.value(QStringLiteral("negativePrompt")).toString();
    request.preserveElements = inputs.value(QStringLiteral("preserveElements")).toString();
    request.avoidElements = inputs.value(QStringLiteral("avoidElements")).toString();
    request.preferredReferenceIds = inputs.value(QStringLiteral("preferredReferenceIds")).toString();
    request.subject = inputs.value(QStringLiteral("subject")).toString();
    request.action = inputs.value(QStringLiteral("action")).toString();
    request.expression = inputs.value(QStringLiteral("expression")).toString();
    request.environment = inputs.value(QStringLiteral("environment")).toString();
    request.framing = inputs.value(QStringLiteral("framing")).toString();
    request.cameraAngle = inputs.value(QStringLiteral("cameraAngle")).toString();
    request.cameraMovement = inputs.value(QStringLiteral("cameraMovement")).toString();
    request.emotion = inputs.value(QStringLiteral("emotion")).toString();
    request.pace = inputs.value(QStringLiteral("pace")).toString();
    request.visualStyle = inputs.value(QStringLiteral("visualStyle")).toString();
    request.motionElements = inputs.value(QStringLiteral("motionElements")).toString();
    request.stillElements = inputs.value(QStringLiteral("stillElements")).toString();
    request.dynamicComicFrames = inputs.value(QStringLiteral("dynamicComicFrames")).toList();
    request.aspectRatio = inputs.value(QStringLiteral("aspectRatio")).toString();
    request.resolution = inputs.value(QStringLiteral("resolution")).toString();
    request.desiredDurationSeconds = inputs.value(QStringLiteral("desiredDurationSeconds")).toInt();
    request.candidateCount = inputs.value(QStringLiteral("candidateCount"), 1).toInt();
    request.contextManifest = snapshot.value(QStringLiteral("baseline")).toMap();
    request.contextManifest.insert(QStringLiteral("options"), contextOptions);
    request.contextManifest.insert(QStringLiteral("availableSources"),
                                   snapshot.value(QStringLiteral("availableSources")));
    request.references = references;
    const std::shared_ptr<AiVideoServiceAdapter> adapter = m_adapterFactory
        ? m_adapterFactory(profile) : nullptr;
    AiVideoServiceCapabilities capabilities;
    if (adapter) capabilities = adapter->capabilities(profile);
    AiVideoPreflight checks = preflightAiVideoRequest(profile, request, capabilities, references);
    int unknownRightsCount = 0;
    for (const QVariant& value : request.contextManifest.value(QStringLiteral("references")).toList()) {
        const QString rights = value.toMap().value(QStringLiteral("rightsStatus")).toString();
        if (rights.isEmpty() || rights == QStringLiteral("unknown")
            || rights == QStringLiteral("pending")) ++unknownRightsCount;
    }
    if (unknownRightsCount > 0) {
        checks.unknowns.append(QStringLiteral("所选参考中有 %1 项来源/权利尚未确认为可用于本次服务。")
                                   .arg(unknownRightsCount));
    }
    m_preflight = {{QStringLiteral("valid"), checks.valid},
        {QStringLiteral("blockers"), checks.blockers}, {QStringLiteral("warnings"), checks.warnings},
        {QStringLiteral("adjustments"), checks.adjustments}, {QStringLiteral("unknowns"), checks.unknowns},
        {QStringLiteral("service"), profile.name}, {QStringLiteral("model"), profile.model},
        {QStringLiteral("networkScope"), profile.usesLoopbackEndpoint()
            ? QStringLiteral("local") : QStringLiteral("external")},
        {QStringLiteral("dataHandlingNote"), profile.dataHandlingNote},
        {QStringLiteral("authorizationRequired"), !profile.usesLoopbackEndpoint()},
        {QStringLiteral("constraintsSource"), capabilities.constraintsSource},
        {QStringLiteral("referenceCount"), references.size()},
        {QStringLiteral("adapterAvailable"), bool(adapter)}};
    if (!checks.valid) {
        setError(checks.blockers.join(QStringLiteral("\n")));
        emit stateChanged();
        return {{QStringLiteral("valid"), false}, {QStringLiteral("preflight"), m_preflight},
            {QStringLiteral("error"), m_errorMessage}};
    }

    QJsonObject manifest = QJsonObject::fromVariantMap(request.contextManifest);
    manifest.insert(QStringLiteral("generationBaseline"),
                    QJsonObject::fromVariantMap(snapshot.value(QStringLiteral("baseline")).toMap()));
    manifest.insert(QStringLiteral("videoTask"), AiVideoTaskRecordCodec::encodeTaskMetadata({
        1, QStringLiteral("single"), request.batchId, {}, shotId, {}}));
    manifest.insert(QStringLiteral("request"), QJsonObject::fromVariantMap(requestMap(request)));
    manifest.insert(QStringLiteral("contextOptions"), QJsonObject::fromVariantMap(contextOptions));
    manifest.insert(QStringLiteral("referenceAssetIds"), QJsonArray::fromStringList(selectedReferenceIds));
    manifest.insert(QStringLiteral("serviceFingerprint"), profileFingerprint(profile));
    manifest.insert(QStringLiteral("serviceConstraints"), QJsonObject{
        {QStringLiteral("source"), capabilities.constraintsSource},
        {QStringLiteral("maximumDurationSeconds"), capabilities.maximumDurationSeconds},
        {QStringLiteral("minimumDurationSeconds"), capabilities.minimumDurationSeconds},
        {QStringLiteral("aspectRatios"), QJsonArray::fromStringList(capabilities.aspectRatios)},
        {QStringLiteral("resolutions"), QJsonArray::fromStringList(capabilities.resolutions)},
        {QStringLiteral("maximumCandidates"), capabilities.maximumCandidates}});
    manifest.insert(QStringLiteral("networkScope"), profile.usesLoopbackEndpoint()
        ? QStringLiteral("local") : QStringLiteral("external"));
    manifest.insert(QStringLiteral("dataHandlingNote"), profile.dataHandlingNote);
    manifest.insert(QStringLiteral("preflightUnknowns"), QJsonArray::fromStringList(checks.unknowns));
    const QString requestText = buildRequestText(request);
    if (requestText.size() > 100000 || QJsonDocument(manifest).toJson().size() > 1000000) {
        setError(QStringLiteral("生成要求或发送范围记录过大，请缩减后重新准备。"));
        return {};
    }
    const QVariantMap taskValues{
        {QStringLiteral("operation"), QStringLiteral("video_generate")},
        {QStringLiteral("targetType"), QStringLiteral("shot")},
        {QStringLiteral("targetId"), shotId},
        {QStringLiteral("targetTitle"), snapshot.value(QStringLiteral("targetTitle"))},
        {QStringLiteral("serviceId"), profile.id}, {QStringLiteral("serviceName"), profile.name},
        {QStringLiteral("endpoint"), profile.endpoint}, {QStringLiteral("model"), profile.model},
        {QStringLiteral("contextManifestJson"), QString::fromUtf8(
            QJsonDocument(manifest).toJson(QJsonDocument::Compact))},
        {QStringLiteral("systemInstruction"), QString()},
        {QStringLiteral("requestText"), requestText}};
    return {{QStringLiteral("valid"), true}, {QStringLiteral("taskValues"), taskValues},
        {QStringLiteral("preflight"), m_preflight},
        {QStringLiteral("requestText"), requestText},
        {QStringLiteral("sources"), request.contextManifest.value(QStringLiteral("selectedContext"))},
        {QStringLiteral("references"), snapshot.value(QStringLiteral("baseline")).toMap()
                                            .value(QStringLiteral("references"))}};
}

bool AiVideoGenerationController::updatePreparedPrompt(const QString& taskId, const QString& prompt)
{
    if (!m_projectController || prompt.trimmed().isEmpty() || prompt.size() > 8000) {
        setError(QStringLiteral("视频生成要求不能为空且最多 8000 字。"));
        return false;
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    if (task.value(QStringLiteral("operation")).toString() != QStringLiteral("video_generate")
        || task.value(QStringLiteral("status")).toString() != QStringLiteral("awaiting_confirmation")) {
        setError(QStringLiteral("视频生成任务不存在或已确认发送。"));
        return false;
    }
    QJsonObject manifest = QJsonDocument::fromJson(
        task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    QVariantMap request = manifest.value(QStringLiteral("request")).toObject().toVariantMap();
    request.insert(QStringLiteral("prompt"), prompt.trimmed());
    const QVariantMap context = manifest.toVariantMap();
    const AiVideoGenerationRequest decoded = decodeRequest(request, context);
    const QString requestText = buildRequestText(decoded);
    if (requestText.size() > 100000) {
        setError(QStringLiteral("本次请求超过视频服务输入上限，请缩减内容。"));
        return false;
    }
    manifest.insert(QStringLiteral("request"), QJsonObject::fromVariantMap(request));
    if (!m_projectController->updateVideoTaskManifest(taskId, manifest)
        || !m_projectController->updateAiTaskRequest(taskId, QString(), requestText)) {
        setError(m_projectController->errorMessage());
        return false;
    }
    setError({});
    setStatus(QStringLiteral("生成要求已更新；请确认预览中的发送范围。"));
    return true;
}

bool AiVideoGenerationController::submitPreparedTask(const QString& taskId)
{
    if (!m_projectController || !m_settingsController || !m_credentialStore) {
        setError(QStringLiteral("视频生成依赖不可用。")); return false;
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    if (task.value(QStringLiteral("operation")).toString() != QStringLiteral("video_generate")
        || task.value(QStringLiteral("status")).toString() != QStringLiteral("awaiting_confirmation")) {
        setError(QStringLiteral("视频任务不再等待发送确认。")); return false;
    }
    const QVariantMap profileValues = findProfile(task.value(QStringLiteral("serviceId")).toString());
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(profileValues);
    const QJsonObject manifest = QJsonDocument::fromJson(
        task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    const QJsonObject requestObject = manifest.value(QStringLiteral("request")).toObject();
    if (profileValues.isEmpty() || profile.capability != QStringLiteral("video")
        || profile.endpoint != task.value(QStringLiteral("endpoint")).toString()
        || profile.name != task.value(QStringLiteral("serviceName")).toString()
        || profile.model != task.value(QStringLiteral("model")).toString()
        || manifest.value(QStringLiteral("serviceFingerprint")).toString() != profileFingerprint(profile)) {
        setError(QStringLiteral("视频服务配置已变化或删除；请求未发送，请重新准备预览。")); return false;
    }
    const auto adapter = m_adapterFactory ? m_adapterFactory(profile) : nullptr;
    if (!adapter) {
        setError(QStringLiteral("当前视频服务没有已实现的协议适配器；已保留预览，未发送请求。")); return false;
    }
    if (!profile.usesLoopbackEndpoint() && !m_settingsController->isServiceAuthorized(profile.id)) {
        setError(QStringLiteral("视频服务授权已撤销或失效，请求未发送。")); return false;
    }
    const QVariantMap options = manifest.value(QStringLiteral("contextOptions")).toObject().toVariantMap();
    const QVariantMap fresh = m_projectController->videoGenerationSnapshot(
        task.value(QStringLiteral("targetId")).toString(), options);
    if (!fresh.value(QStringLiteral("valid")).toBool()) {
        setError(QStringLiteral("镜头或所选上下文已变化；请求未发送，请刷新预览。")); return false;
    }
    if (QJsonObject::fromVariantMap(fresh.value(QStringLiteral("baseline")).toMap())
        != manifest.value(QStringLiteral("generationBaseline")).toObject()) {
        setError(QStringLiteral("所选分镜、剧本、设定或参考素材已变化；请求未发送。")); return false;
    }
    QStringList referenceIds = manifest.value(QStringLiteral("referenceAssetIds")).toVariant().toStringList();
    QString referenceError;
    QList<AiVideoReference> references = m_projectController->videoGenerationReferences(
        referenceIds, &referenceError);
    if (!referenceError.isEmpty()) { setError(referenceError); return false; }
    QVariantMap context = fresh.value(QStringLiteral("baseline")).toMap();
    context.insert(QStringLiteral("selectedContext"),
                   manifest.value(QStringLiteral("selectedContext")).toArray().toVariantList());
    context.insert(QStringLiteral("references"), manifest.value(QStringLiteral("references")).toArray().toVariantList());
    AiVideoGenerationRequest request = decodeRequest(requestObject.toVariantMap(), context);
    request.references = references;
    request.contextManifest = context;
    const AiVideoServiceCapabilities caps = adapter->capabilities(profile);
    const AiVideoPreflight checks = preflightAiVideoRequest(profile, request, caps, references);
    if (!checks.valid) { setError(checks.blockers.join(QStringLiteral("\n"))); return false; }
    QString secret;
    QString credentialError;
    if (!m_credentialStore->retrieve(profile.id, &secret, &credentialError)) {
        setError(credentialError); return false;
    }
    QJsonObject submissionManifest = manifest;
    submissionManifest.insert(QStringLiteral("authorization"), QJsonObject{
        {QStringLiteral("state"), profile.usesLoopbackEndpoint()
             ? QStringLiteral("not_required") : QStringLiteral("authorized")},
        {QStringLiteral("checkedAt"), QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}});
    if (!m_projectController->updateVideoTaskManifest(taskId, submissionManifest)) {
        secret.fill(QChar(0));
        setError(m_projectController->errorMessage());
        return false;
    }
    if (!m_projectController->setAiTaskRunning(taskId)) {
        secret.fill(QChar(u'\0'));
        setError(m_projectController->errorMessage()); return false;
    }

    auto cancelFlag = std::make_shared<std::atomic_bool>(false);
    QPointer<AiVideoGenerationController> guard(this);
    QThread* worker = QThread::create([guard, adapter, profile, request, taskId,
                                       secret = std::move(secret), cancelFlag]() mutable {
        QString providerTaskId;
        QString error;
        if (!adapter->submit(profile, secret, request, &providerTaskId, &error)) {
            const QString safe = serviceErrorWithAdvice(
                QStringLiteral("submission_failed"), safeAdapterError(error, secret));
            secret.fill(QChar(u'\0'));
            if (guard) QMetaObject::invokeMethod(guard, [guard, taskId, safe] {
                if (guard) guard->finishTask(taskId, false, QStringLiteral("submission_failed"), safe);
            }, Qt::QueuedConnection);
            return;
        }
        // 服务轮询所需的短期密钥副本只留在工作线程，并在所有退出路径清除。
        QString pollingSecret = secret;
        secret.fill(QChar(u'\0'));
        QString status = QStringLiteral("queued");
        for (int attempt = 0; attempt < 900; ++attempt) {
            if (cancelFlag->load(std::memory_order_relaxed)) {
                if (adapter->capabilities(profile).supportsCancellation) {
                    QString ignored;
                    adapter->cancel(profile, pollingSecret, providerTaskId, &ignored);
                }
                pollingSecret.fill(QChar(u'\0'));
                if (guard) QMetaObject::invokeMethod(guard, [guard, taskId] {
                    if (guard) guard->finishTask(taskId, false, QStringLiteral("cancelled"),
                        QStringLiteral("已停止等待任务；服务端是否停止处理无法确认。"));
                }, Qt::QueuedConnection);
                return;
            }
            AiVideoJobSnapshot snapshot;
            if (!adapter->poll(profile, pollingSecret, providerTaskId, &snapshot, &error)) {
                const QString safe = serviceErrorWithAdvice(
                    QStringLiteral("poll_failed"), safeAdapterError(error, pollingSecret));
                pollingSecret.fill(QChar(u'\0'));
                if (guard) QMetaObject::invokeMethod(guard, [guard, taskId, safe] {
                    if (guard) guard->finishTask(taskId, false, QStringLiteral("poll_failed"), safe);
                }, Qt::QueuedConnection);
                return;
            }
            status = snapshot.normalizedStatus;
            const double progress = snapshot.progress;
            if (guard) QMetaObject::invokeMethod(guard, [guard, taskId, progress, status] {
                if (guard) emit guard->progressChanged(taskId, progress, status);
            }, Qt::QueuedConnection);
            if (status == QStringLiteral("succeeded")) break;
            if (status == QStringLiteral("failed") || status == QStringLiteral("cancelled")
                || status == QStringLiteral("rejected")) {
                pollingSecret.fill(QChar(u'\0'));
                if (guard) QMetaObject::invokeMethod(guard, [guard, taskId, status] {
                    if (guard) guard->finishTask(taskId, false, status,
                        QStringLiteral("视频服务未完成此任务，已保留错误状态，可检查后重试。"));
                }, Qt::QueuedConnection);
                return;
            }
            if (status != QStringLiteral("queued") && status != QStringLiteral("running")) {
                pollingSecret.fill(QChar(u'\0'));
                if (guard) QMetaObject::invokeMethod(guard, [guard, taskId] {
                    if (guard) guard->finishTask(taskId, false, QStringLiteral("invalid_status"),
                        QStringLiteral("服务返回无法识别的任务状态；未保存为成功。"));
                }, Qt::QueuedConnection);
                return;
            }
            QThread::msleep(2000);
        }
        if (status != QStringLiteral("succeeded")) {
            pollingSecret.fill(QChar(u'\0'));
            if (guard) QMetaObject::invokeMethod(guard, [guard, taskId] {
                if (guard) guard->finishTask(taskId, false, QStringLiteral("timeout"),
                    QStringLiteral("视频服务任务超过最长等待时间；远端状态未知。"));
            }, Qt::QueuedConnection);
            return;
        }
        QList<AiVideoCandidatePayload> candidates;
        if (!adapter->fetchCandidates(profile, pollingSecret, providerTaskId, &candidates, &error)) {
            const QString safe = serviceErrorWithAdvice(
                QStringLiteral("download_failed"), safeAdapterError(error, pollingSecret));
            pollingSecret.fill(QChar(u'\0'));
            if (guard) QMetaObject::invokeMethod(guard, [guard, taskId, safe] {
                if (guard) guard->finishTask(taskId, false, QStringLiteral("download_failed"), safe);
            }, Qt::QueuedConnection);
            return;
        }
        pollingSecret.fill(QChar(u'\0'));
        qint64 bytes = 0;
        for (const AiVideoCandidatePayload& candidate : candidates) bytes += candidate.content.size();
        if (candidates.isEmpty() || candidates.size() > request.candidateCount
            || candidates.size() > 8 || bytes > 512LL * 1024LL * 1024LL) {
            if (guard) QMetaObject::invokeMethod(guard, [guard, taskId] {
                if (guard) guard->finishTask(taskId, false, QStringLiteral("invalid_result"),
                    QStringLiteral("服务结果为空或超出本地候选数量/总大小限制，未保存。"));
            }, Qt::QueuedConnection);
            return;
        }
        if (guard) QMetaObject::invokeMethod(guard,
            [guard, taskId, candidates = std::move(candidates)]() mutable {
                if (guard) guard->finishTask(taskId, true, {}, {}, candidates);
            }, Qt::QueuedConnection);
    });
    m_workers.insert(taskId, worker);
    m_cancelFlags.insert(taskId, cancelFlag);
    connect(worker, &QThread::finished, this, [this, taskId] { cleanWorker(taskId); });
    worker->start();
    m_preparedTaskId = taskId;
    setError({});
    setStatus(QStringLiteral("视频任务已提交；各候选仍需人工审核。"));
    emit stateChanged();
    return true;
}

bool AiVideoGenerationController::cancelTask(const QString& taskId)
{
    if (m_projectController) {
        const QVariantMap task = m_projectController->aiTask(taskId);
        const QJsonObject manifest = QJsonDocument::fromJson(
            task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
        AiVideoTaskMetadata metadata;
        if (AiVideoTaskRecordCodec::decodeTaskMetadata(
                manifest.value(QStringLiteral("videoTask")).toObject(),
                task.value(QStringLiteral("targetType")).toString(),
                task.value(QStringLiteral("targetId")).toString(), &metadata)
            && metadata.kind == QStringLiteral("batch")) {
            return cancelBatch(taskId);
        }
    }
    const auto found = m_cancelFlags.find(taskId);
    if (found == m_cancelFlags.end()) {
        if (m_projectController && m_projectController->cancelAiTask(taskId)) {
            refreshBatchStatusForChild(taskId);
            setError({}); setStatus(QStringLiteral("已取消尚未发送的任务。")); return true;
        }
        setError(m_projectController ? m_projectController->errorMessage()
                                     : QStringLiteral("视频任务控制器不可用。"));
        return false;
    }
    found.value()->store(true, std::memory_order_relaxed);
    setStatus(QStringLiteral("已请求取消；正在等待服务返回可确认状态。"));
    return true;
}

bool AiVideoGenerationController::submitPreparedBatch(const QString& batchTaskId)
{
    if (!m_projectController) return false;
    const QVariantMap parentTask = m_projectController->aiTask(batchTaskId);
    const QJsonObject manifest = QJsonDocument::fromJson(
        parentTask.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    AiVideoTaskMetadata metadata;
    QString error;
    if (parentTask.value(QStringLiteral("operation")).toString()
            != QStringLiteral("video_generate")
        || parentTask.value(QStringLiteral("status")).toString()
               != QStringLiteral("awaiting_confirmation")
        || !AiVideoTaskRecordCodec::decodeTaskMetadata(
            manifest.value(QStringLiteral("videoTask")).toObject(),
            parentTask.value(QStringLiteral("targetType")).toString(),
            parentTask.value(QStringLiteral("targetId")).toString(), &metadata, &error)
        || metadata.kind != QStringLiteral("batch")) {
        setError(error.isEmpty() ? QStringLiteral("视频批次不再等待提交确认。") : error);
        return false;
    }
    // 缺少真实协议时保留整个发送预览，不把尚未发送的镜头批量标为失败。
    for (const QString& id : metadata.childTaskIds) {
        const QVariantMap child = m_projectController->aiTask(id);
        if (child.value(QStringLiteral("status")).toString() != QStringLiteral("awaiting_confirmation")) continue;
        const AiServiceProfile profile = AiServiceProfile::fromVariantMap(
            findProfile(child.value(QStringLiteral("serviceId")).toString()));
        if (!m_adapterFactory || !m_adapterFactory(profile)) {
            setError(QStringLiteral("批次中的视频服务没有可用协议适配器；预览已保留，未发送。"));
            return false;
        }
    }
    if (!m_projectController->updateAiVideoBatchStatus(batchTaskId, QStringLiteral("running"))) {
        setError(m_projectController->errorMessage());
        return false;
    }
    QStringList queued;
    for (const QString& childTaskId : metadata.childTaskIds) {
        const QVariantMap child = m_projectController->aiTask(childTaskId);
        if (child.value(QStringLiteral("status")).toString()
            != QStringLiteral("awaiting_confirmation")) continue;
        queued.append(childTaskId);
    }
    if (queued.isEmpty()) {
        m_projectController->updateAiVideoBatchStatus(
            batchTaskId, QStringLiteral("failed"), QStringLiteral("批次中没有待确认的镜头子任务。"));
        setError(QStringLiteral("批次中没有待确认的镜头子任务。"));
        return false;
    }
    m_batchQueues.insert(batchTaskId, queued);
    dispatchNextBatchChild(batchTaskId);
    m_preparedTaskId = batchTaskId;
    setStatus(QStringLiteral("已逐镜头提交批次；每个结果仍需独立审核。"));
    emit stateChanged();
    return true;
}

bool AiVideoGenerationController::cancelBatch(const QString& batchTaskId)
{
    if (!m_projectController) return false;
    const QVariantMap parentTask = m_projectController->aiTask(batchTaskId);
    const QJsonObject manifest = QJsonDocument::fromJson(
        parentTask.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    AiVideoTaskMetadata metadata;
    QString error;
    if (!AiVideoTaskRecordCodec::decodeTaskMetadata(
            manifest.value(QStringLiteral("videoTask")).toObject(),
            parentTask.value(QStringLiteral("targetType")).toString(),
            parentTask.value(QStringLiteral("targetId")).toString(), &metadata, &error)
        || metadata.kind != QStringLiteral("batch")) {
        setError(error.isEmpty() ? QStringLiteral("所选任务不是有效的视频批次。") : error);
        return false;
    }
    m_batchQueues.remove(batchTaskId);
    bool allAccepted = true;
    for (const QString& childTaskId : metadata.childTaskIds) {
        const QString status = m_projectController->aiTask(childTaskId)
                                   .value(QStringLiteral("status")).toString();
        if (status == QStringLiteral("running") || status == QStringLiteral("awaiting_confirmation")) {
            allAccepted = cancelTask(childTaskId) && allAccepted;
        }
    }
    if (parentTask.value(QStringLiteral("status")).toString()
            == QStringLiteral("awaiting_confirmation") && allAccepted) {
        m_projectController->updateAiVideoBatchStatus(
            batchTaskId, QStringLiteral("cancelled"), QStringLiteral("用户在发送前取消了整个视频批次。"));
    } else {
        refreshBatchStatusForChild(metadata.childTaskIds.first());
    }
    setStatus(QStringLiteral("已向未完成镜头发送取消请求；已完成候选会保留。"));
    return allAccepted;
}

bool AiVideoGenerationController::videoTaskAdapterAvailable(const QString& taskId) const
{
    if (!m_projectController || !m_settingsController || !m_credentialStore || !m_adapterFactory)
        return false;
    const QVariantMap task = m_projectController->aiTask(taskId);
    const QVariantMap values = findProfile(task.value(QStringLiteral("serviceId")).toString());
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(values);
    if (task.value(QStringLiteral("operation")).toString() != QStringLiteral("video_generate")
        || values.isEmpty() || profile.capability != QStringLiteral("video")
        || profile.endpoint != task.value(QStringLiteral("endpoint")).toString()
        || profile.model != task.value(QStringLiteral("model")).toString()
        || !m_adapterFactory(profile)) return false;
    return profile.usesLoopbackEndpoint() || m_settingsController->isServiceAuthorized(profile.id);
}

QString AiVideoGenerationController::prepareRetry(const QString& taskId)
{
    if (!m_projectController) return {};
    const QVariantMap original = m_projectController->aiTask(taskId);
    const QString status = original.value(QStringLiteral("status")).toString();
    if (original.value(QStringLiteral("operation")).toString() != QStringLiteral("video_generate")
        || (status != QStringLiteral("failed") && status != QStringLiteral("cancelled")
            && status != QStringLiteral("interrupted"))) {
        setError(QStringLiteral("只有失败、取消或中断的视频任务可重新准备。")); return {};
    }
    QJsonObject manifest = QJsonDocument::fromJson(
        original.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    AiVideoTaskMetadata metadata;
    if (!AiVideoTaskRecordCodec::decodeTaskMetadata(
            manifest.value(QStringLiteral("videoTask")).toObject(),
            original.value(QStringLiteral("targetType")).toString(),
            original.value(QStringLiteral("targetId")).toString(), &metadata)
        || metadata.kind == QStringLiteral("batch")) {
        setError(QStringLiteral("请对具体失败镜头创建新尝试。")); return {};
    }
    const QVariantMap request = manifest.value(QStringLiteral("request")).toObject().toVariantMap();
    QVariantMap retryInputs = request;
    retryInputs.insert(QStringLiteral("contextOptions"),
        manifest.value(QStringLiteral("contextOptions")).toObject().toVariantMap());
    retryInputs.insert(QStringLiteral("referenceAssetIds"),
        manifest.value(QStringLiteral("referenceAssetIds")).toVariant().toStringList());
    QVariantMap prepared = buildPreparedTask(
        original.value(QStringLiteral("targetId")).toString(),
        original.value(QStringLiteral("serviceId")).toString(), retryInputs);
    if (!prepared.value(QStringLiteral("valid")).toBool()) return {};
    QVariantMap retryValues = prepared.value(QStringLiteral("taskValues")).toMap();
    QJsonObject retryManifest = QJsonDocument::fromJson(
        retryValues.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    retryManifest.insert(QStringLiteral("previousTaskId"), taskId);
    retryValues.insert(QStringLiteral("contextManifestJson"), QString::fromUtf8(
        QJsonDocument(retryManifest).toJson(QJsonDocument::Compact)));
    const QString newTaskId = m_projectController->prepareAiTask(retryValues);
    if (newTaskId.isEmpty()) { setError(m_projectController->errorMessage()); return {}; }
    m_preparedTaskId = newTaskId;
    setError({}); setStatus(QStringLiteral("已创建新尝试，请复核发送内容和授权后再确认。"));
    emit stateChanged();
    return newTaskId;
}

void AiVideoGenerationController::finishTask(const QString& taskId, bool success,
                                             const QString& category, const QString& message,
                                             const QList<AiVideoCandidatePayload>& candidates)
{
    if (!m_projectController) return;
    const QVariantMap current = m_projectController->aiTask(taskId);
    if (current.value(QStringLiteral("status")).toString() != QStringLiteral("running")) {
        return;
    }
    bool saved = false;
    QString error = message;
    if (success) {
        saved = m_projectController->saveAiVideoCandidates(taskId, candidates, &error);
        if (!saved) {
            m_projectController->failAiTask(taskId, QStringLiteral("storage_failed"), error);
        }
    } else {
        saved = m_projectController->failAiTask(taskId, category, message);
    }
    if (!success || !saved) setError(error);
    else setError({});
    setStatus(success && saved ? QStringLiteral("视频候选已保存，尚未自动接受。")
                               : QStringLiteral("视频任务已结束；请查看错误信息并单独重试。"));
    refreshBatchStatusForChild(taskId);
}

void AiVideoGenerationController::refreshBatchStatusForChild(const QString& childTaskId)
{
    if (!m_projectController) return;
    const QVariantMap child = m_projectController->aiTask(childTaskId);
    if (child.value(QStringLiteral("operation")).toString() != QStringLiteral("video_generate")) return;
    const QJsonObject childManifest = QJsonDocument::fromJson(
        child.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    AiVideoTaskMetadata childMetadata;
    if (!AiVideoTaskRecordCodec::decodeTaskMetadata(
            childManifest.value(QStringLiteral("videoTask")).toObject(),
            child.value(QStringLiteral("targetType")).toString(),
            child.value(QStringLiteral("targetId")).toString(), &childMetadata)
        || childMetadata.kind != QStringLiteral("shot")) return;
    const QVariantMap parent = m_projectController->aiTask(childMetadata.parentTaskId);
    if (parent.value(QStringLiteral("operation")).toString() != QStringLiteral("video_generate")) return;
    const QJsonObject parentManifest = QJsonDocument::fromJson(
        parent.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    AiVideoTaskMetadata parentMetadata;
    if (!AiVideoTaskRecordCodec::decodeTaskMetadata(
            parentManifest.value(QStringLiteral("videoTask")).toObject(),
            parent.value(QStringLiteral("targetType")).toString(),
            parent.value(QStringLiteral("targetId")).toString(), &parentMetadata)
        || parentMetadata.kind != QStringLiteral("batch")
        || parent.value(QStringLiteral("status")).toString() != QStringLiteral("running")) return;

    int succeeded = 0;
    int failed = 0;
    int cancelled = 0;
    int rejectedCandidates = 0;
    int pending = 0;
    for (const QString& id : parentMetadata.childTaskIds) {
        const QString status = m_projectController->aiTask(id)
                                   .value(QStringLiteral("status")).toString();
        // 用户拒绝已保存的候选不改变生成完成事实；服务拒绝请求已归一为 failed。
        if (status == QStringLiteral("rejected")) {
            ++succeeded;
            ++rejectedCandidates;
        } else if (status == QStringLiteral("succeeded") || status == QStringLiteral("accepted")) {
            ++succeeded;
        }
        else if (status == QStringLiteral("failed") || status == QStringLiteral("interrupted")) ++failed;
        else if (status == QStringLiteral("cancelled")) ++cancelled;
        else ++pending;
    }
    if (pending > 0) return;
    QString status;
    if (succeeded == parentMetadata.childTaskIds.size()) status = QStringLiteral("succeeded");
    else if (succeeded > 0) status = QStringLiteral("partial_success");
    else if (failed == 0 && cancelled > 0) status = QStringLiteral("cancelled");
    else status = QStringLiteral("failed");
    m_projectController->updateAiVideoBatchStatus(childMetadata.parentTaskId, status,
        QStringLiteral("镜头结果：生成成功 %1，服务失败 %2，取消 %3；候选被拒绝 %4。")
            .arg(succeeded).arg(failed).arg(cancelled).arg(rejectedCandidates));
}

void AiVideoGenerationController::cleanWorker(const QString& taskId)
{
    m_cancelFlags.remove(taskId);
    QThread* worker = m_workers.take(taskId);
    if (worker && worker->isFinished()) worker->deleteLater();
    // 等上一个工作线程退出后才发下一镜头，避免无界并发和共享适配器并发调用。
    const QStringList batches = m_batchQueues.keys();
    QStringList activeBatches;
    for (auto it = m_activeBatchChildren.cbegin(); it != m_activeBatchChildren.cend(); ++it) {
        if (it.value() == taskId) activeBatches.append(it.key());
    }
    for (const QString& batch : activeBatches) m_activeBatchChildren.remove(batch);
    for (const QString& batch : batches) {
        QTimer::singleShot(0, this, [this, batch] { dispatchNextBatchChild(batch); });
    }
    emit stateChanged();
}

QVariantMap AiVideoGenerationController::findProfile(const QString& profileId) const
{
    if (!m_settingsController || profileId.isEmpty()) return {};
    for (const QVariant& value : m_settingsController->profiles()) {
        const QVariantMap profile = value.toMap();
        if (profile.value(QStringLiteral("id")).toString() == profileId) return profile;
    }
    return {};
}

void AiVideoGenerationController::setError(const QString& message)
{
    if (m_errorMessage == message) return;
    m_errorMessage = message; emit stateChanged();
}

void AiVideoGenerationController::setStatus(const QString& message)
{
    if (m_statusMessage == message) return;
    m_statusMessage = message; emit stateChanged();
}

} // namespace sceneforge::ai
