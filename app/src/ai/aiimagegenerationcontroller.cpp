#include "aiimagegenerationcontroller.h"

#include "aisettingscontroller.h"
#include "aiserviceprofile.h"
#include "../project/projectcontroller.h"

#include <QDateTime>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

namespace sceneforge::ai {
namespace {

QString contextualRequest(const QString& prompt, const QVariantMap& snapshot)
{
    const QByteArray context = QJsonDocument::fromVariant(
        snapshot.value(QStringLiteral("selectedContext"))).toJson(QJsonDocument::Compact);
    return QStringLiteral("用户的图片创作要求：\n%1\n\n用户选择的视觉上下文（不含未勾选资料）：\n%2")
        .arg(prompt.trimmed(), context.isEmpty() ? QStringLiteral("{}") : QString::fromUtf8(context));
}

} // namespace

AiImageGenerationController::AiImageGenerationController(
    project::ProjectController* projectController,
    AiSettingsController* settingsController,
    AiCredentialStore* credentialStore,
    QObject* parent)
    : QObject(parent),
      m_projectController(projectController),
      m_settingsController(settingsController),
      m_credentialStore(credentialStore)
{
    if (m_projectController) {
        connect(this, &AiImageGenerationController::stateChanged, m_projectController, [this] {
            m_projectController->setAiGenerationActive(this, busy());
        });
    }
    connect(&m_adapter, &AiImageServiceAdapter::candidatesReady,
            this, &AiImageGenerationController::onCandidatesReady);
    connect(&m_adapter, &AiImageServiceAdapter::requestFailed,
            this, &AiImageGenerationController::onFailure);
}

QString AiImageGenerationController::preparedTaskId() const { return m_preparedTaskId; }
bool AiImageGenerationController::busy() const { return !m_networkTasks.isEmpty(); }
QString AiImageGenerationController::errorMessage() const { return m_errorMessage; }
QString AiImageGenerationController::statusMessage() const { return m_statusMessage; }

QString AiImageGenerationController::prepareTask(const QString& referenceId,
                                                  const QString& prompt,
                                                  const QString& profileId,
                                                  const QString& size,
                                                  int candidateCount,
                                                  const QVariantMap& contextOptions)
{
    if (!m_projectController || !m_settingsController || !m_credentialStore) {
        setError(QStringLiteral("图片生成所需的作品、服务设置或凭据库不可用。"));
        return {};
    }
    const QString trimmedPrompt = prompt.trimmed();
    if (trimmedPrompt.isEmpty() || trimmedPrompt.size() > 4000) {
        setError(QStringLiteral("请填写 1–4000 字的图片生成要求。"));
        return {};
    }
    const QVariantMap profileValues = findProfile(profileId);
    if (profileValues.isEmpty()
        || profileValues.value(QStringLiteral("capability")).toString() != QStringLiteral("image")) {
        setError(QStringLiteral("请选择已配置的图片生成服务。"));
        return {};
    }
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(profileValues);
    QString profileError;
    if (!profile.isValid(&profileError)) {
        setError(profileError);
        return {};
    }
    if (!m_credentialStore->contains(profile.id)) {
        setError(QStringLiteral("所选图片服务尚未配置凭据。"));
        return {};
    }
    if (!profile.usesLoopbackEndpoint()
        && !m_settingsController->isServiceAuthorized(profile.id)) {
        setError(QStringLiteral("所选外部服务尚未授权；请先在 AI 服务设置中查看数据处理说明并授权。"));
        return {};
    }
    if (candidateCount < 1 || candidateCount > 4) {
        setError(QStringLiteral("候选数量只支持 1–4 张。"));
        return {};
    }
    QStringList selectedInputIds = contextOptions.value(QStringLiteral("assetIds")).toStringList();
    selectedInputIds.removeDuplicates();
    if (!selectedInputIds.isEmpty() && candidateCount != 1) {
        setError(QStringLiteral("使用参考图片时当前协议每次生成 1 张；可重新提交生成其他候选。"));
        return {};
    }

    const QVariantMap context = m_projectController->visualGenerationSnapshot(referenceId, contextOptions);
    if (!context.value(QStringLiteral("valid")).toBool()) {
        setError(context.value(QStringLiteral("error")).toString());
        return {};
    }
    QString referenceError;
    const QList<QByteArray> inputImages = m_projectController->visualGenerationReferenceImages(
        referenceId, selectedInputIds, &referenceError);
    if (!selectedInputIds.isEmpty() && (inputImages.size() != selectedInputIds.size()
        || !referenceError.isEmpty())) {
        setError(referenceError.isEmpty() ? QStringLiteral("参考图片读取失败，未创建任务。") : referenceError);
        return {};
    }

    const QVariantMap normalizedOptions = context.value(QStringLiteral("contextOptions")).toMap();
    QJsonObject manifest{
        {QStringLiteral("format"), QStringLiteral("sceneforge.image-generation.v1")},
        {QStringLiteral("projectId"), context.value(QStringLiteral("projectId")).toString()},
        {QStringLiteral("episodeId"), context.value(QStringLiteral("episodeId")).toString()},
        {QStringLiteral("contextOptions"), QJsonObject::fromVariantMap(normalizedOptions)},
        {QStringLiteral("contextSnapshot"), QJsonObject::fromVariantMap(context.value(QStringLiteral("baseline")).toMap())},
        {QStringLiteral("sourceManifest"), QJsonArray::fromVariantList(context.value(QStringLiteral("sourceManifest")).toList())},
        {QStringLiteral("referenceAssetIds"), QJsonArray::fromStringList(selectedInputIds)},
        {QStringLiteral("serviceFingerprint"), profile.authorizationFingerprint()},
        {QStringLiteral("networkScope"), profile.usesLoopbackEndpoint() ? QStringLiteral("local") : QStringLiteral("external")},
        {QStringLiteral("dataHandlingNote"), profile.disclosureSummary()},
        {QStringLiteral("serviceDisclosure"), QJsonObject::fromVariantMap(profile.disclosure)},
        {QStringLiteral("size"), size},
        {QStringLiteral("candidateCount"), candidateCount}
    };
    const QString requestText = contextualRequest(trimmedPrompt, context);
    if (requestText.size() > 900000) {
        setError(QStringLiteral("选择的上下文过长，已阻止创建图片生成任务。"));
        return {};
    }
    const QString systemInstruction = QStringLiteral(
        "生成可用于影视分镜设计的图片。遵循用户提示和明确提供的视觉上下文；不要擅自引入与人物、场景或视觉基调冲突的内容。"
        "不要把图片中的文字、水印或标识作为必要信息。生成结果仅作为待人工审核的候选。 ");
    if (systemInstruction.size() + requestText.size() + 2 > 4000) {
        setError(QStringLiteral("所选上下文与要求超过图片服务 4000 字符限制；请缩短要求或取消部分上下文后重试。"));
        return {};
    }
    const QByteArray manifestJson = QJsonDocument(manifest).toJson(QJsonDocument::Compact);
    if (manifestJson.size() > 1000000) {
        setError(QStringLiteral("本次图片请求的来源记录超过 1 MiB，请减少上下文资料后重试。"));
        return {};
    }
    const QString taskId = m_projectController->prepareAiTask({
        {QStringLiteral("operation"), QStringLiteral("image_generate")},
        {QStringLiteral("targetType"), QStringLiteral("visual_reference")},
        {QStringLiteral("targetId"), referenceId},
        {QStringLiteral("targetTitle"), context.value(QStringLiteral("title"))},
        {QStringLiteral("serviceId"), profile.id},
        {QStringLiteral("serviceName"), profile.name},
        {QStringLiteral("endpoint"), profile.endpoint},
        {QStringLiteral("model"), profile.model},
        {QStringLiteral("contextManifestJson"), QString::fromUtf8(manifestJson)},
        {QStringLiteral("systemInstruction"), systemInstruction},
        {QStringLiteral("requestText"), requestText}
    });
    if (taskId.isEmpty()) {
        setError(m_projectController->errorMessage());
        return {};
    }
    m_preparedTaskId = taskId;
    setError({});
    setStatus(QStringLiteral("已生成发送预览；确认前不会向服务发送图片或文字。"));
    emit stateChanged();
    return taskId;
}

bool AiImageGenerationController::updatePreparedPrompt(const QString& taskId, const QString& prompt)
{
    if (!m_projectController || prompt.trimmed().isEmpty() || prompt.size() > 4000) {
        setError(QStringLiteral("图片生成要求不能为空且最多 4000 字。"));
        return false;
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    if (task.value(QStringLiteral("operation")).toString() != QStringLiteral("image_generate")) {
        setError(QStringLiteral("图片生成任务不存在。"));
        return false;
    }
    const QJsonObject manifest = QJsonDocument::fromJson(
        task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    const QVariantMap snapshot = manifest.value(QStringLiteral("contextSnapshot")).toObject().toVariantMap();
    const QString requestText = contextualRequest(prompt, snapshot);
    if (task.value(QStringLiteral("systemInstruction")).toString().size() + requestText.size() + 2 > 4000) {
        setError(QStringLiteral("所选上下文与要求超过图片服务 4000 字符限制；请求尚未更新。"));
        return false;
    }
    if (!m_projectController->updateAiTaskRequest(taskId,
            task.value(QStringLiteral("systemInstruction")).toString(), requestText)) {
        setError(m_projectController->errorMessage());
        return false;
    }
    setError({});
    setStatus(QStringLiteral("图片要求已更新；请复核发送内容后确认。"));
    return true;
}

bool AiImageGenerationController::submitPreparedTask(const QString& taskId)
{
    if (!m_projectController || !m_settingsController || !m_credentialStore) {
        setError(QStringLiteral("图片生成依赖不可用。"));
        return false;
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    if (task.value(QStringLiteral("operation")).toString() != QStringLiteral("image_generate")
        || task.value(QStringLiteral("status")).toString() != QStringLiteral("awaiting_confirmation")) {
        setError(QStringLiteral("图片任务不再等待发送确认。"));
        return false;
    }
    const QString profileId = task.value(QStringLiteral("serviceId")).toString();
    const QVariantMap profileValues = findProfile(profileId);
    if (profileValues.isEmpty()) {
        setError(QStringLiteral("图片服务配置已删除；请求未发送。"));
        return false;
    }
    const AiServiceProfile profile = AiServiceProfile::fromVariantMap(profileValues);
    const QJsonObject manifest = QJsonDocument::fromJson(
        task.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    if (profile.capability != QStringLiteral("image")
        || profile.endpoint != task.value(QStringLiteral("endpoint")).toString()
        || profile.name != task.value(QStringLiteral("serviceName")).toString()
        || profile.model != task.value(QStringLiteral("model")).toString()
        || manifest.value(QStringLiteral("serviceFingerprint")).toString() != profile.authorizationFingerprint()) {
        setError(QStringLiteral("图片服务或数据处理说明已变化；请重新检查发送范围。"));
        return false;
    }
    if (!profile.usesLoopbackEndpoint() && !m_settingsController->isServiceAuthorized(profileId)) {
        setError(QStringLiteral("图片服务授权已撤销或失效，请求未发送。"));
        return false;
    }
    const QVariantMap options = manifest.value(QStringLiteral("contextOptions")).toObject().toVariantMap();
    const QVariantMap fresh = m_projectController->visualGenerationSnapshot(task.value(QStringLiteral("targetId")).toString(), options);
    const QVariantMap baseline = manifest.value(QStringLiteral("contextSnapshot")).toObject().toVariantMap();
    if (!fresh.value(QStringLiteral("valid")).toBool()
        || QJsonObject::fromVariantMap(fresh.value(QStringLiteral("baseline")).toMap())
            != QJsonObject::fromVariantMap(baseline)) {
        setError(QStringLiteral("发送前视觉参考或所选资料已变化；请求未发送，请刷新预览。"));
        return false;
    }
    const QStringList inputIds = manifest.value(QStringLiteral("referenceAssetIds")).toVariant().toStringList();
    QString readError;
    const QList<QByteArray> references = m_projectController->visualGenerationReferenceImages(
        task.value(QStringLiteral("targetId")).toString(), inputIds, &readError);
    if (!readError.isEmpty() || references.size() != inputIds.size()) {
        setError(readError.isEmpty() ? QStringLiteral("参考图片不可用；请求未发送。") : readError);
        return false;
    }
    QString secret;
    QString credentialError;
    if (!m_credentialStore->retrieve(profileId, &secret, &credentialError)) {
        setError(credentialError);
        return false;
    }
    if (!m_projectController->setAiTaskRunning(taskId)) {
        secret.fill(QChar(u'\0'));
        setError(m_projectController->errorMessage());
        return false;
    }
    QString adapterError;
    QString retainedSecret = secret;
    const QString servicePrompt = task.value(QStringLiteral("systemInstruction")).toString()
        + QStringLiteral("\n\n") + task.value(QStringLiteral("requestText")).toString();
    const QString networkTaskId = m_adapter.submit(profile, secret,
        servicePrompt,
        manifest.value(QStringLiteral("size")).toString(),
        manifest.value(QStringLiteral("candidateCount")).toInt(1), references, &adapterError);
    secret.fill(QChar(u'\0'));
    if (networkTaskId.isEmpty()) {
        QString redactedError = adapterError;
        if (!retainedSecret.isEmpty()) redactedError.replace(retainedSecret, QStringLiteral("[已隐藏]"));
        m_projectController->failAiTask(taskId, QStringLiteral("invalid_request"), redactedError);
        setError(redactedError);
        retainedSecret.fill(QChar(u'\0'));
        return false;
    }
    m_networkTasks.insert(networkTaskId, taskId);
    m_networkSecrets.insert(networkTaskId, retainedSecret);
    retainedSecret.fill(QChar(u'\0'));
    m_preparedTaskId = taskId;
    setError({});
    setStatus(QStringLiteral("已发送图片生成请求；等待服务返回候选。"));
    emit stateChanged();
    return true;
}

bool AiImageGenerationController::cancelTask(const QString& taskId)
{
    if (!m_projectController) {
        setError(QStringLiteral("作品控制器不可用。"));
        return false;
    }
    const QVariantMap task = m_projectController->aiTask(taskId);
    bool networkCancelled = false;
    if (task.value(QStringLiteral("status")).toString() == QStringLiteral("running")) {
        for (auto found = m_networkTasks.cbegin(); found != m_networkTasks.cend(); ++found) {
            if (found.value() == taskId) {
                networkCancelled = m_adapter.cancel(found.key());
                break;
            }
        }
        if (m_projectController->aiTask(taskId).value(QStringLiteral("status")).toString()
            == QStringLiteral("cancelled")) {
            setError({});
            setStatus(QStringLiteral("已请求取消；服务端是否收到或停止处理无法确认。"));
            return true;
        }
    }
    if (!m_projectController->cancelAiTask(taskId)) {
        setError(m_projectController->errorMessage());
        return false;
    }
    setError({});
    setStatus(networkCancelled ? QStringLiteral("已请求取消；服务端是否停止处理无法确认。")
                               : QStringLiteral("已取消，未发送请求。"));
    return true;
}

QString AiImageGenerationController::prepareRetry(const QString& taskId)
{
    if (!m_projectController) {
        setError(QStringLiteral("作品控制器不可用。"));
        return {};
    }
    const QVariantMap original = m_projectController->aiTask(taskId);
    const QString status = original.value(QStringLiteral("status")).toString();
    if (original.value(QStringLiteral("operation")).toString() != QStringLiteral("image_generate")
        || (status != QStringLiteral("failed") && status != QStringLiteral("cancelled")
            && status != QStringLiteral("interrupted"))) {
        setError(QStringLiteral("只有失败、取消或中断的图片任务可重试。"));
        return {};
    }
    const QJsonObject manifest = QJsonDocument::fromJson(
        original.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    const QVariantMap fresh = m_projectController->visualGenerationSnapshot(
        original.value(QStringLiteral("targetId")).toString(),
        manifest.value(QStringLiteral("contextOptions")).toObject().toVariantMap());
    if (!fresh.value(QStringLiteral("valid")).toBool()
        || QJsonObject::fromVariantMap(fresh.value(QStringLiteral("baseline")).toMap())
            != QJsonObject::fromVariantMap(manifest.value(QStringLiteral("contextSnapshot")).toObject().toVariantMap())) {
        setError(QStringLiteral("原始输入已变化，不能直接重试；请重新准备任务并核对内容。"));
        return {};
    }
    QVariantMap retry = original;
    retry.remove(QStringLiteral("id"));
    retry.insert(QStringLiteral("status"), QStringLiteral("awaiting_confirmation"));
    retry.insert(QStringLiteral("candidateText"), QString());
    retry.insert(QStringLiteral("errorCategory"), QString());
    retry.insert(QStringLiteral("errorMessage"), QString());
    const QString newTaskId = m_projectController->prepareAiTask(retry);
    if (newTaskId.isEmpty()) {
        setError(m_projectController->errorMessage());
        return {};
    }
    m_preparedTaskId = newTaskId;
    setError({});
    setStatus(QStringLiteral("已创建新的尝试；请重新复核发送范围后确认。"));
    emit stateChanged();
    return newTaskId;
}

void AiImageGenerationController::clearError() { setError({}); }

QVariantMap AiImageGenerationController::findProfile(const QString& profileId) const
{
    if (!m_settingsController || profileId.isEmpty()) return {};
    for (const QVariant& value : m_settingsController->profiles()) {
        const QVariantMap profile = value.toMap();
        if (profile.value(QStringLiteral("id")).toString() == profileId) return profile;
    }
    return {};
}

void AiImageGenerationController::setError(const QString& message)
{
    if (m_errorMessage == message) return;
    m_errorMessage = message;
    emit stateChanged();
}

void AiImageGenerationController::setStatus(const QString& message)
{
    if (m_statusMessage == message) return;
    m_statusMessage = message;
    emit stateChanged();
}

void AiImageGenerationController::onCandidatesReady(const QString& networkTaskId,
                                                     const QList<QByteArray>& images,
                                                     const QVariantMap& usage)
{
    const QString taskId = m_networkTasks.take(networkTaskId);
    if (taskId.isEmpty()) return;
    QString secret = m_networkSecrets.take(networkTaskId);
    secret.fill(QChar(u'\0'));
    QString saveError;
    if (m_projectController && m_projectController->saveAiImageCandidates(taskId, images, usage, &saveError)) {
        setError({});
        setStatus(QStringLiteral("图片候选已保存在视觉参考中，仍需人工比较和采用。"));
    } else {
        if (m_projectController) m_projectController->failAiTask(taskId, QStringLiteral("stale_or_save_failed"), saveError);
        setError(saveError.isEmpty() ? QStringLiteral("图片候选保存失败。") : saveError);
        setStatus(QStringLiteral("响应未写入正式图片；请检查目标和本地保存状态。"));
    }
    emit stateChanged();
}

void AiImageGenerationController::onFailure(const QString& networkTaskId,
                                             const QString& category,
                                             const QString& message)
{
    const QString taskId = m_networkTasks.take(networkTaskId);
    if (taskId.isEmpty()) return;
    QString secret = m_networkSecrets.take(networkTaskId);
    QString safeMessage = message;
    if (!secret.isEmpty()) safeMessage.replace(secret, QStringLiteral("[已隐藏]"));
    secret.fill(QChar(u'\0'));
    if (m_projectController) m_projectController->failAiTask(taskId, category, safeMessage);
    if (category != QStringLiteral("cancelled")) setError(safeMessage);
    setStatus(category == QStringLiteral("cancelled")
        ? QStringLiteral("已请求取消；服务端是否收到或停止处理无法确认。")
        : QStringLiteral("图片生成失败；视觉参考未改变。"));
    emit stateChanged();
}

} // namespace sceneforge::ai
