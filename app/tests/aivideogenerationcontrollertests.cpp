#include "../src/ai/aivideogenerationcontroller.h"
#include "../src/ai/aivideotaskrecordcodec.h"
#include "../src/ai/aisettingscontroller.h"
#include "../src/ai/aicredentialstore.h"
#include "../src/ai/aiserviceprofile.h"
#include "../src/project/projectcontroller.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QHash>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>
#include <QUuid>

#include <iostream>
#include <algorithm>
#include <atomic>
#include <memory>
#include <stdexcept>

using namespace sceneforge::ai;
using namespace sceneforge::project;

namespace {

void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

QString uuid()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

class MemoryCredentialStore final : public AiCredentialStore {
public:
    bool store(const QString& id, const QString& secret, QString*) override
    { values.insert(id, secret); return true; }
    bool retrieve(const QString& id, QString* secret, QString* error) const override
    {
        const auto found = values.constFind(id);
        if (found == values.cend() || !secret) {
            if (error) *error = QStringLiteral("测试凭据不存在。");
            return false;
        }
        *secret = *found;
        return true;
    }
    bool remove(const QString& id, QString*) override { return values.remove(id) > 0; }
    bool contains(const QString& id) const override { return values.contains(id); }
    QHash<QString, QString> values;
};

class FixtureVideoAdapter final : public AiVideoServiceAdapter {
public:
    AiVideoServiceCapabilities capabilities(const AiServiceProfile&) const override
    {
        AiVideoServiceCapabilities result;
        result.visualTypes = {QStringLiteral("live_action"), QStringLiteral("animation_2d"),
                              QStringLiteral("animation_3d"), QStringLiteral("dynamic_comic")};
        result.aspectRatios = {QStringLiteral("9:16"), QStringLiteral("16:9")};
        result.resolutions = {QStringLiteral("720p")};
        result.minimumDurationSeconds = 1;
        result.maximumDurationSeconds = 30;
        result.maximumCandidates = 3;
        result.maximumImageReferences = 2;
        result.supportsCancellation = true;
        result.canEstimateUsage = false;
        result.constraintsSource = QStringLiteral("controller-fixture (模拟限制)");
        return result;
    }

    bool submit(const AiServiceProfile&, const QString& secret,
                const AiVideoGenerationRequest& request, QString* providerTaskId,
                QString* error) override
    {
        ++submitCount;
        cancelled = false;
        if (secret != QStringLiteral("fixture-secret") || request.prompt.isEmpty()
            || !providerTaskId) {
            if (error) *error = QStringLiteral("模拟任务输入无效。");
            return false;
        }
        if (request.cameraAngle == QStringLiteral("低机位仰拍")) {
            sawLowCameraAngle = true;
        }
        sawIntentionalChange = request.continuityIntent == QStringLiteral("intentional_change")
            && request.continuityChangeNote == QStringLiteral("主角本场换上深色外套。");
        const QByteArray sentContext = QJsonDocument::fromVariant(request.contextManifest)
                                           .toJson(QJsonDocument::Compact);
        if (sentContext.contains(QStringLiteral("保留设定内容").toUtf8())) ++includedContextCount;
        if (sentContext.contains(QStringLiteral("待排除设定内容").toUtf8())
            || sentContext.contains(QStringLiteral("待排除剧本内容").toUtf8())) ++excludedContextCount;
        *providerTaskId = uuid();
        m_shots.insert(*providerTaskId, request.shotId);
        return true;
    }

    bool poll(const AiServiceProfile&, const QString& secret, const QString& providerTaskId,
              AiVideoJobSnapshot* snapshot, QString* error) override
    {
        if (secret != QStringLiteral("fixture-secret")
            || !m_shots.contains(providerTaskId) || !snapshot) {
            if (error) *error = QStringLiteral("模拟任务查询失败。");
            return false;
        }
        if (failNextPoll) {
            failNextPoll = false;
            if (error) *error = QStringLiteral("429 too many requests for bearer fixture-secret");
            return false;
        }
        if (m_shots.value(providerTaskId) == failShotId) {
            if (error) *error = QStringLiteral("模拟单镜头失败。");
            return false;
        }
        if (m_shots.value(providerTaskId) == heldShotId && !releaseHeldShot.load()) {
            ++heldPollCount;
            snapshot->normalizedStatus = QStringLiteral("running");
            snapshot->progress = 0.5;
            return true;
        }
        if (remainRunning && !cancelled) {
            snapshot->normalizedStatus = QStringLiteral("running");
            snapshot->progress = 0.25;
            return true;
        }
        snapshot->normalizedStatus = QStringLiteral("succeeded");
        snapshot->progress = 1.0;
        return true;
    }

    bool fetchCandidates(const AiServiceProfile&, const QString& secret,
                         const QString& providerTaskId,
                         QList<AiVideoCandidatePayload>* candidates,
                         QString* error) override
    {
        if (secret != QStringLiteral("fixture-secret")
            || !m_shots.contains(providerTaskId) || !candidates) {
            if (error) *error = QStringLiteral("模拟候选下载失败。");
            return false;
        }
        AiVideoCandidatePayload candidate;
        candidate.providerCandidateId = QStringLiteral("fixture-candidate-1");
        candidate.format = QStringLiteral("mp4");
        candidate.mimeType = QStringLiteral("video/mp4");
        candidate.content = QByteArray(4, '\0') + QByteArrayLiteral("ftypisomfixture");
        candidate.durationMilliseconds = 5000;
        candidate.audioStatus = QStringLiteral("unknown");
        candidates->append(candidate);
        return true;
    }

    bool cancel(const AiServiceProfile&, const QString&, const QString&,
                QString*) override
    {
        ++cancelCount;
        cancelled = true;
        return true;
    }

    std::atomic_int submitCount = 0;
    std::atomic_int cancelCount = 0;
    std::atomic_bool sawLowCameraAngle = false;
    std::atomic_bool sawIntentionalChange = false;
    std::atomic_int includedContextCount = 0;
    std::atomic_int excludedContextCount = 0;
    std::atomic_int heldPollCount = 0;
    std::atomic_bool releaseHeldShot = false;
    QString heldShotId;
    bool failNextPoll = false;
    bool remainRunning = false;
    bool cancelled = false;
    QString failShotId;
    QHash<QString, QString> m_shots;
};

QVariantMap videoProfile()
{
    return {{QStringLiteral("name"), QStringLiteral("模拟视频")},
        {QStringLiteral("capability"), QStringLiteral("video")},
        {QStringLiteral("protocol"), QStringLiteral("video_unverified")},
        {QStringLiteral("endpoint"), QStringLiteral("https://video.example.invalid/generate")},
        {QStringLiteral("model"), QStringLiteral("fixture-video")},
        {QStringLiteral("dataHandlingNote"), QStringLiteral("仅用于自动化测试。")}};
}

void waitForIdle(AiVideoGenerationController& controller)
{
    QEventLoop loop;
    QTimer timer;
    timer.setInterval(10);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        if (!controller.busy()) loop.quit();
    });
    timer.start();
    QTimer::singleShot(10000, &loop, &QEventLoop::quit);
    loop.exec();
    timer.stop();
    require(!controller.busy(), QStringLiteral("模拟视频任务未在超时前结束：%1；状态：%2")
                .arg(controller.preparedTaskId(), controller.statusMessage()));
}

void verifyPreviewAndLifecycle()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建视频控制器测试目录。"));
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeAiTests"));
    QCoreApplication::setApplicationName(QStringLiteral("AiVideoGenerationControllerTests"));
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.path());

    MemoryCredentialStore credentials;
    AiSettingsController settings(&credentials);
    const QString profileId = settings.upsertProfile(videoProfile());
    require(!profileId.isEmpty() && credentials.store(profileId,
        QStringLiteral("fixture-secret"), nullptr), settings.errorMessage());
    require(settings.authorizeExternalService(profileId), settings.errorMessage());

    ProjectController projects;
    require(projects.setLibraryRoot(QDir(temporary.path()).filePath(QStringLiteral("作品库")))
            && projects.createProject(QStringLiteral("视频请求测试"), QString())
            && projects.createScene(), projects.errorMessage());
    const QString sceneId = projects.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    require(projects.updateSceneTitle(sceneId, QStringLiteral("旧站台·夜"))
                && projects.createShot(sceneId), projects.errorMessage());
    require(projects.updateSceneBreakdown(projects.sceneDetailsSnapshot(sceneId), {
                {QStringLiteral("visualToneException"),
                 QStringLiteral("本场回忆采用黑白二维线稿，沿用角色服装。")}}), projects.errorMessage());
    const QString shotId = projects.shots().first().toMap()
                               .value(QStringLiteral("id")).toString();
    require(projects.updateShot(shotId, QStringLiteral("门口镜头"),
                                QStringLiteral("镜头中角色推门进入站台。")),
            projects.errorMessage());
    require(projects.createBibleItem(QStringLiteral("character"), QStringLiteral("林岚"),
                                     QStringLiteral("黑色长发，右眉有浅疤。")),
            projects.errorMessage());
    const QString characterId = projects.bibleItems().first().toMap()
                                    .value(QStringLiteral("id")).toString();
    require(projects.updateBibleItemDetail(characterId, QStringLiteral("appearance"),
                                           QStringLiteral("黑色长发，右眉有浅疤。"))
                && projects.updateBibleItemDetail(characterId, QStringLiteral("costume"),
                                                  QStringLiteral("深蓝色长风衣"))
                && projects.updateBibleItemDetail(characterId, QStringLiteral("hairstyle"),
                                                  QStringLiteral("齐肩微卷发"))
                && projects.updateBibleItemDetail(characterId, QStringLiteral("ageAppearance"),
                                                  QStringLiteral("约三十岁"))
                && projects.updateBibleItemDetail(characterId, QStringLiteral("bodyType"),
                                                  QStringLiteral("高挑偏瘦"))
                && projects.updateBibleItemDetail(characterId, QStringLiteral("signatureFeatures"),
                                                  QStringLiteral("右眉尾有一道浅疤"))
                && projects.setShotBibleReference(shotId, characterId, true),
            projects.errorMessage());
    require(projects.createShot(sceneId), projects.errorMessage());
    const QVariantList initialShots = projects.shots();
    const QString secondShotId = initialShots.last().toMap()
                                     .value(QStringLiteral("id")).toString();
    for (const QVariant& shot : initialShots) {
        require(projects.setShotContentStatus(shot.toMap().value(QStringLiteral("id")).toString(),
                                              QStringLiteral("confirmed")),
                projects.errorMessage());
    }
    auto adapter = std::make_shared<FixtureVideoAdapter>();
    AiVideoGenerationController controller(&projects, &settings, &credentials,
        [adapter](const AiServiceProfile&) { return adapter; });
    QVariantMap inputs{
        {QStringLiteral("prompt"), QStringLiteral("角色推開門，停在逆光中。")},
        {QStringLiteral("visualType"), QStringLiteral("live_action")},
        {QStringLiteral("continuityIntent"), QStringLiteral("intentional_change")},
        {QStringLiteral("continuityChangeNote"), QStringLiteral("主角本场换上深色外套。")},
        {QStringLiteral("preferredReferenceElements"),
         QStringLiteral("林岚的外观、深色外套与站台冷色灯光。")},
        {QStringLiteral("action"), QStringLiteral("推門並回頭")},
        {QStringLiteral("cameraAngle"), QStringLiteral("低机位仰拍")},
        {QStringLiteral("motionElements"), QStringLiteral("角色與門")},
        {QStringLiteral("stillElements"), QStringLiteral("走廊背景")},
        {QStringLiteral("aspectRatio"), QStringLiteral("9:16")},
        {QStringLiteral("resolution"), QStringLiteral("720p")},
        {QStringLiteral("desiredDurationSeconds"), 5},
        {QStringLiteral("candidateCount"), 1},
        {QStringLiteral("contextOptions"), QVariantMap{
            {QStringLiteral("includeBrief"), false}, {QStringLiteral("includeScene"), true},
            {QStringLiteral("includeShot"), true}, {QStringLiteral("includeScript"), false},
            {QStringLiteral("includeBible"), true}}}};
    AiVideoGenerationController previewOnly(&projects, &settings, &credentials);
    const QVariantMap offlinePreview = previewOnly.prepareTask(shotId, profileId, inputs);
    const QString offlineTaskId = offlinePreview.value(QStringLiteral("taskId")).toString();
    require(!offlineTaskId.isEmpty()
                && !offlinePreview.value(QStringLiteral("preflight")).toMap()
                       .value(QStringLiteral("adapterAvailable")).toBool()
                && !previewOnly.submitPreparedTask(offlineTaskId)
                && projects.aiTask(offlineTaskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("awaiting_confirmation"),
            QStringLiteral("没有视频协议适配器时仍发送了预览任务。"));
    const QVariantMap offlineChecks = offlinePreview.value(QStringLiteral("preflight")).toMap();
    const QJsonObject offlineManifest = QJsonDocument::fromJson(projects.aiTask(offlineTaskId)
        .value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(offlineChecks.value(QStringLiteral("candidateCount")).toInt() == 1
                && !offlineChecks.value(QStringLiteral("warnings")).toStringList().isEmpty()
                && offlineManifest.value(QStringLiteral("preflightWarnings")).toVariant()
                       .toStringList() == offlineChecks.value(QStringLiteral("warnings")).toStringList()
                && offlineManifest.value(QStringLiteral("preflightAdjustments")).isArray(),
            QStringLiteral("单镜头预检未保存提示和调整建议，或未暴露候选数量。"));
    require(previewOnly.cancelTask(offlineTaskId), projects.errorMessage());
    const QVariantMap staleScenePreview = controller.prepareTask(shotId, profileId, inputs);
    const QString staleSceneTaskId = staleScenePreview.value(QStringLiteral("taskId")).toString();
    require(!staleSceneTaskId.isEmpty(), controller.errorMessage());
    require(projects.updateSceneBreakdown(projects.sceneDetailsSnapshot(sceneId), {
                {QStringLiteral("visualToneException"), QStringLiteral("本场改为彩色三维画面。")}}),
            projects.errorMessage());
    require(!controller.submitPreparedTask(staleSceneTaskId) && adapter->submitCount.load() == 0
                && controller.errorMessage().contains(QStringLiteral("已变化")),
            QStringLiteral("场次视觉例外改变后仍按旧预览发送请求。"));
    require(controller.cancelTask(staleSceneTaskId)
                && projects.updateSceneBreakdown(projects.sceneDetailsSnapshot(sceneId), {
                    {QStringLiteral("visualToneException"),
                     QStringLiteral("本场回忆采用黑白二维线稿，沿用角色服装。")}}), projects.errorMessage());
    const QVariantMap prepared = controller.prepareTask(shotId, profileId, inputs);
    const QString firstTaskId = prepared.value(QStringLiteral("taskId")).toString();
    const QJsonObject preparedManifest = QJsonDocument::fromJson(projects.aiTask(firstTaskId)
        .value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(prepared.value(QStringLiteral("preflight")).toMap()
                .value(QStringLiteral("constraints")).toStringList()
                    .contains(QStringLiteral("时长至多 30 秒"))
                && preparedManifest.value(QStringLiteral("preflightConstraints")).toVariant()
                       .toStringList().contains(QStringLiteral("时长至多 30 秒")),
            QStringLiteral("服务已知时长限制未提供给预览或未保存至历史任务。"));
    require(prepared.value(QStringLiteral("valid")).toBool() && !firstTaskId.isEmpty()
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("走廊背景"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("机位：低机位仰拍"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("连续性意图：有意改变已确认设定"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("有意变化说明：主角本场换上深色外套。"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("优先参考：林岚的外观、深色外套与站台冷色灯光。"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("场次：旧站台·夜"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("本场视觉基调例外：本场回忆采用黑白二维线稿，沿用角色服装。"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("镜头：门口镜头"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("描述：镜头中角色推门进入站台。"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("创作设定：林岚"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("设定类别：角色"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("确定程度：暂定"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("补充设定："))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("外观：黑色长发，右眉有浅疤。"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("常用服装：深蓝色长风衣"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("发型：齐肩微卷发"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("年龄感：约三十岁"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("体态：高挑偏瘦"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("标志特征：右眉尾有一道浅疤"))
                && prepared.value(QStringLiteral("requestText")).toString()
                       .contains(QStringLiteral("视觉类型：实拍感"))
                && !prepared.value(QStringLiteral("requestText")).toString()
                        .contains(QStringLiteral("live_action"))
                && !prepared.value(QStringLiteral("requestText")).toString()
                        .contains(QStringLiteral("provisional"))
                && !prepared.value(QStringLiteral("requestText")).toString()
                        .contains(QStringLiteral("certaintyStatus"))
                && !prepared.value(QStringLiteral("requestText")).toString()
                        .contains(QStringLiteral("{\"")),
            QStringLiteral("预览没有包括预期的生成要求或上下文。\n错误：%1\n摘要：%2")
                .arg(controller.errorMessage(),
                     prepared.value(QStringLiteral("requestText")).toString()));

    QVariantMap externalValues = videoProfile();
    externalValues.insert(QStringLiteral("name"), QStringLiteral("模拟外部视频服务"));
    externalValues.insert(QStringLiteral("endpoint"),
                          QStringLiteral("https://video.example.invalid/generate"));
    const QString externalProfileId = settings.upsertProfile(externalValues);
    require(!externalProfileId.isEmpty()
                && settings.saveCredential(externalProfileId, QStringLiteral("fixture-secret"))
                && settings.authorizeExternalService(externalProfileId),
            settings.errorMessage());
    const QVariantMap revokedPreview = controller.prepareTask(shotId, externalProfileId, inputs);
    const QString revokedTaskId = revokedPreview.value(QStringLiteral("taskId")).toString();
    require(!revokedTaskId.isEmpty(), controller.errorMessage());
    const int submissionsBeforeRevoke = adapter->submitCount.load();
    require(settings.revokeServiceAuthorization(externalProfileId), settings.errorMessage());
    require(!controller.submitPreparedTask(revokedTaskId)
                && adapter->submitCount.load() == submissionsBeforeRevoke
                && projects.aiTask(revokedTaskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("awaiting_confirmation")
                && controller.errorMessage().contains(QStringLiteral("授权已撤销")),
            QStringLiteral("外部服务授权撤销后仍提交了视频请求。"));
    require(controller.cancelTask(revokedTaskId), controller.errorMessage());

    const QString shotDescription = projects.shots().first().toMap()
                                        .value(QStringLiteral("description")).toString();
    require(projects.updateShot(shotId, QStringLiteral("门口镜头"),
                                shotDescription + QStringLiteral(" 背景改成白天。")),
            projects.errorMessage());
    require(!controller.submitPreparedTask(firstTaskId) && adapter->submitCount.load() == 0
                && projects.aiTask(firstTaskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("awaiting_confirmation"),
            QStringLiteral("上下文变化后仍提交了旧镜头请求。"));
    require(controller.cancelTask(firstTaskId), controller.errorMessage());

    const QVariantMap retryPreview = controller.prepareTask(shotId, profileId, inputs);
    const QString taskId = retryPreview.value(QStringLiteral("taskId")).toString();
    require(!taskId.isEmpty(), controller.errorMessage());
    require(controller.updatePreparedPrompt(taskId, QStringLiteral("角色推開門後停留三秒。")),
            controller.errorMessage());
    const QVariantMap updatedTask = projects.aiTask(taskId);
    require(updatedTask.value(QStringLiteral("requestText")).toString()
                .contains(QStringLiteral("停留三秒")),
            QStringLiteral("人工編輯的生成要求沒有更新至持久化預覽。"));
    require(controller.submitPreparedTask(taskId), controller.errorMessage());
    waitForIdle(controller);
    const QVariantMap completed = projects.aiTask(taskId);
    const QJsonObject completedManifest = QJsonDocument::fromJson(
        completed.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(completed.value(QStringLiteral("status")).toString() == QStringLiteral("succeeded")
                && projects.aiVideoCandidates(taskId).size() == 1
                && adapter->submitCount.load() == 1
                && adapter->sawLowCameraAngle.load()
                && adapter->sawIntentionalChange.load()
                && completedManifest.value(QStringLiteral("request")).toObject()
                       .value(QStringLiteral("cameraAngle")).toString()
                           == QStringLiteral("低机位仰拍")
                && completedManifest.value(QStringLiteral("request")).toObject()
                       .value(QStringLiteral("continuityIntent")).toString()
                           == QStringLiteral("intentional_change")
                && completedManifest.value(QStringLiteral("request")).toObject()
                       .value(QStringLiteral("continuityChangeNote")).toString()
                           == QStringLiteral("主角本场换上深色外套。")
                && completedManifest.value(QStringLiteral("authorization")).toObject()
                       .value(QStringLiteral("state")).toString() == QStringLiteral("authorized")
                && !completedManifest.value(QStringLiteral("authorization")).toObject()
                        .value(QStringLiteral("checkedAt")).toString().isEmpty(),
            controller.errorMessage().isEmpty() ? QStringLiteral("單鏡頭視頻生命周期未完成。")
                                                 : controller.errorMessage());
    require(projects.aiVideoCandidateContextFreshness(taskId)
                .value(QStringLiteral("status")).toString() == QStringLiteral("current"),
            QStringLiteral("刚生成的候选被误报为上下文已过期。"));
    const QString currentDescription = projects.shots().first().toMap()
                                          .value(QStringLiteral("description")).toString();
    require(projects.updateShot(shotId, QStringLiteral("后续修改镜头"),
                                currentDescription + QStringLiteral(" 加入过期提示验证。")),
            projects.errorMessage());
    require(projects.aiVideoCandidateContextFreshness(taskId)
                .value(QStringLiteral("status")).toString() == QStringLiteral("changed"),
            QStringLiteral("上游镜头发生变化时没有标记已保存视频候选可能过期。"));
    const QVariantMap failedPreview = controller.prepareTask(shotId, profileId, inputs);
    const QString failedTaskId = failedPreview.value(QStringLiteral("taskId")).toString();
    adapter->failNextPoll = true;
    require(controller.submitPreparedTask(failedTaskId), controller.errorMessage());
    waitForIdle(controller);
    const QVariantMap failedTask = projects.aiTask(failedTaskId);
    require(failedTask.value(QStringLiteral("status")).toString() == QStringLiteral("failed")
                && !failedTask.value(QStringLiteral("errorMessage")).toString()
                       .contains(QStringLiteral("fixture-secret"))
                && failedTask.value(QStringLiteral("errorMessage")).toString()
                       .contains(QStringLiteral("限流")),
            QStringLiteral("服务错误未落盘为失败状态，或凭据泄漏到错误信息。"));
    const QString retriedTaskId = controller.prepareRetry(failedTaskId);
    const QVariantMap retriedTask = projects.aiTask(retriedTaskId);
    const QJsonObject retriedManifest = QJsonDocument::fromJson(
        retriedTask.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(!retriedTaskId.isEmpty()
                && retriedTask.value(QStringLiteral("status")).toString()
                       == QStringLiteral("awaiting_confirmation")
                && retriedManifest.value(QStringLiteral("request")).toObject()
                       .value(QStringLiteral("cameraAngle")).toString()
                           == QStringLiteral("低机位仰拍")
                && retriedManifest.value(QStringLiteral("request")).toObject()
                       .value(QStringLiteral("continuityIntent")).toString()
                           == QStringLiteral("intentional_change")
                && retriedManifest.value(QStringLiteral("request")).toObject()
                       .value(QStringLiteral("continuityChangeNote")).toString()
                           == QStringLiteral("主角本场换上深色外套。"),
            QStringLiteral("失败任务没有生成新的待确认尝试。"));
    require(controller.cancelTask(retriedTaskId), controller.errorMessage());

    adapter->remainRunning = true;
    const QVariantMap cancelPreview = controller.prepareTask(shotId, profileId, inputs);
    const QString cancelTaskId = cancelPreview.value(QStringLiteral("taskId")).toString();
    require(controller.submitPreparedTask(cancelTaskId), controller.errorMessage());
    require(projects.aiGenerationBusy() && !projects.closeProject(),
            QStringLiteral("视频请求运行期间允许关闭作品。"));
    require(controller.cancelTask(cancelTaskId), controller.errorMessage());
    waitForIdle(controller);
    require(!projects.aiGenerationBusy(), QStringLiteral("视频取消后残留作品切换保护。"));
    require(projects.aiTask(cancelTaskId).value(QStringLiteral("status")).toString()
                == QStringLiteral("cancelled") && adapter->cancelCount.load() == 1,
            QStringLiteral("正在运行的服务任务没有尽力取消或保存取消状态。"));
    adapter->remainRunning = false;
    adapter->cancelled = false;

    for (const QVariant& shot : projects.shots()) {
        require(projects.setShotContentStatus(shot.toMap().value(QStringLiteral("id")).toString(),
                                              QStringLiteral("confirmed")),
                projects.errorMessage());
    }
    QVariantMap batchInputs = inputs;
    batchInputs.insert(QStringLiteral("prompt"), QStringLiteral("本场公共要求：自然电影质感。"));
    batchInputs.insert(QStringLiteral("continuityIntent"), QStringLiteral("maintain"));
    batchInputs.insert(QStringLiteral("continuityChangeNote"), QString());
    batchInputs.insert(QStringLiteral("preferredReferenceElements"),
                       QStringLiteral("全场优先参考自然肤色和中性光线。"));
    QVariantMap overrides{{secondShotId, QVariantMap{
        {QStringLiteral("prompt"), QStringLiteral("本镜头专属要求：角色回头。")},
        {QStringLiteral("preferredReferenceElements"),
         QStringLiteral("角色外套和车站蓝光。")},
        {QStringLiteral("cameraAngle"), QStringLiteral("高机位俯拍")},
        {QStringLiteral("continuityIntent"), QStringLiteral("intentional_change")},
        {QStringLiteral("continuityChangeNote"), QStringLiteral("本镜头主角换装。")},
        {QStringLiteral("action"), QStringLiteral("回头并停顿")}}}};
    const int taskCountBeforeBatch = projects.aiGenerationTasks().size();
    require(projects.setShotContentStatus(secondShotId, QStringLiteral("draft")),
            projects.errorMessage());
    const QVariantMap unconfirmedShot = controller.prepareBatch(sceneId, profileId, batchInputs,
                                                                 overrides, true);
    require(!unconfirmedShot.value(QStringLiteral("valid")).toBool()
                && projects.aiGenerationTasks().size() == taskCountBeforeBatch,
            QStringLiteral("存在未确认分镜时仍创建了视频批次。"));
    require(projects.setShotContentStatus(secondShotId, QStringLiteral("confirmed")),
            projects.errorMessage());
    const QVariantMap unconfirmed = controller.prepareBatch(sceneId, profileId, batchInputs,
                                                             overrides, false);
    require(!unconfirmed.value(QStringLiteral("valid")).toBool()
                && projects.aiGenerationTasks().size() == taskCountBeforeBatch,
            QStringLiteral("未确认分镜时创建了批次任务。"));
    const QVariantMap invalidOverrides{{secondShotId, QVariantMap{
        {QStringLiteral("desiredDurationSeconds"), 31}}}};
    const int submitsBeforePreflight = adapter->submitCount.load();
    const QVariantMap rejectedBatch = controller.prepareBatch(sceneId, profileId, batchInputs,
                                                                 invalidOverrides, true);
    const QVariantMap rejectedChecks = rejectedBatch.value(QStringLiteral("preflight")).toMap();
    require(!rejectedBatch.value(QStringLiteral("valid")).toBool()
                && !rejectedBatch.value(QStringLiteral("targetTitle")).toString().isEmpty()
                && !rejectedChecks.value(QStringLiteral("valid")).toBool()
                && rejectedChecks.value(QStringLiteral("adjustments")).toStringList()
                       .contains(QStringLiteral("可拆分镜头，或调整至不超过 30 秒。"))
                && projects.aiGenerationTasks().size() == taskCountBeforeBatch
                && adapter->submitCount.load() == submitsBeforePreflight,
            QStringLiteral("后续镜头预检失败丢失调整建议，或留下了半批次/发送了请求。"));
    const QVariantMap batch = controller.prepareBatch(sceneId, profileId, batchInputs,
                                                       overrides, true);
    const QString batchId = batch.value(QStringLiteral("taskId")).toString();
    const QVariantList childPreviews = batch.value(QStringLiteral("children")).toList();
    require(batch.value(QStringLiteral("valid")).toBool() && !batchId.isEmpty()
                && childPreviews.size() == 2
                && batch.value(QStringLiteral("preflight")).toMap()
                       .value(QStringLiteral("candidateCount")).toInt() == 2,
            controller.errorMessage().isEmpty() ? QStringLiteral("批次预览缺少场次镜头。")
                                                 : controller.errorMessage());
    QString retriableTask;
    for (const QVariant& childPreview : childPreviews) {
        const QVariantMap item = childPreview.toMap();
        const QVariantMap child = projects.aiTask(item.value(QStringLiteral("taskId")).toString());
        require(child.value(QStringLiteral("targetId")).toString()
                    == item.value(QStringLiteral("shotId")).toString()
                    && child.value(QStringLiteral("status")).toString()
                           == QStringLiteral("awaiting_confirmation"),
                QStringLiteral("批量镜头预览没有保留稳定镜头身份。"));
        if (item.value(QStringLiteral("shotId")).toString() == secondShotId) {
            retriableTask = child.value(QStringLiteral("id")).toString();
            require(child.value(QStringLiteral("requestText")).toString()
                        .contains(QStringLiteral("角色回头")),
                    QStringLiteral("逐镜头覆盖没有进入该镜头发送预览。"));
            const QJsonObject childManifest = QJsonDocument::fromJson(
                child.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
            require(childManifest.value(QStringLiteral("request")).toObject()
                        .value(QStringLiteral("cameraAngle")).toString()
                            == QStringLiteral("高机位俯拍")
                        && child.value(QStringLiteral("requestText")).toString()
                            .contains(QStringLiteral("机位：高机位俯拍"))
                        && child.value(QStringLiteral("requestText")).toString()
                            .contains(QStringLiteral("优先参考：角色外套和车站蓝光。"))
                        && childManifest.value(QStringLiteral("request")).toObject()
                            .value(QStringLiteral("preferredReferenceElements")).toString()
                                == QStringLiteral("角色外套和车站蓝光。")
                        && child.value(QStringLiteral("requestText")).toString()
                            .contains(QStringLiteral("有意变化说明：本镜头主角换装。"))
                        && childManifest.value(QStringLiteral("request")).toObject()
                            .value(QStringLiteral("continuityIntent")).toString()
                                == QStringLiteral("intentional_change"),
                    QStringLiteral("逐镜头机位覆盖未进入预览和持久化请求。"));
        }
    }
    adapter->failShotId = secondShotId;
    require(controller.submitPreparedBatch(batchId), controller.errorMessage());
    waitForIdle(controller);
    const QVariantMap finishedBatch = projects.aiTask(batchId);
    require(finishedBatch.value(QStringLiteral("status")).toString()
                == QStringLiteral("partial_success")
                && !projects.aiVideoCandidates(childPreviews.first().toMap()
                    .value(QStringLiteral("taskId")).toString()).isEmpty()
                && projects.aiVideoCandidates(retriableTask).isEmpty()
                && projects.aiTask(retriableTask).value(QStringLiteral("status")).toString()
                    == QStringLiteral("failed"),
            QStringLiteral("批次部分成功没有保留完成候选或标记失败镜头。"));
    const QVariantMap failedShot = std::find_if(childPreviews.cbegin(), childPreviews.cend(),
        [&secondShotId](const QVariant& value) {
            return value.toMap().value(QStringLiteral("shotId")).toString() == secondShotId;
        })->toMap();
    const QString failedShotTitle = failedShot.value(QStringLiteral("title")).toString();
    const QVariantList shotsBeforeRetry = projects.shots();
    const auto failedShotRecord = std::find_if(shotsBeforeRetry.cbegin(),
        shotsBeforeRetry.cend(), [&secondShotId](const QVariant& value) {
            return value.toMap().value(QStringLiteral("id")).toString() == secondShotId;
        });
    require(failedShotRecord != shotsBeforeRetry.cend(), QStringLiteral("失败镜头记录不存在。"));
    const QString failedShotDescription = failedShotRecord->toMap()
                                              .value(QStringLiteral("description")).toString();
    require(projects.updateShot(secondShotId, failedShotTitle + QStringLiteral("（修订）"),
                                failedShotDescription + QStringLiteral(" 失败后更新的视觉设定。")),
            projects.errorMessage());
    const QString independentRetry = controller.prepareRetry(retriableTask);
    require(!independentRetry.isEmpty(), controller.errorMessage());
    const QVariantMap retryTask = projects.aiTask(independentRetry);
    const QJsonObject retryManifest = QJsonDocument::fromJson(
        retryTask.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    const QJsonObject oldManifest = QJsonDocument::fromJson(
        projects.aiTask(retriableTask).value(QStringLiteral("contextManifestJson"))
            .toString().toUtf8()).object();
    require(retryManifest.value(QStringLiteral("videoTask")).toObject()
                .value(QStringLiteral("batchId")).toString()
                    != oldManifest.value(QStringLiteral("videoTask")).toObject()
                           .value(QStringLiteral("batchId")).toString()
                && retryManifest.value(QStringLiteral("previousTaskId")).toString() == retriableTask,
            QStringLiteral("失败镜头重试没有成为可追溯的独立尝试。"));
    require(projects.aiVideoCandidateContextFreshness(independentRetry)
                .value(QStringLiteral("status")).toString() == QStringLiteral("current")
                && retryTask.value(QStringLiteral("targetTitle")).toString()
                    == failedShotTitle + QStringLiteral("（修订）"),
            QStringLiteral("失败重试没有捕获当前修订后的镜头和上下文。"));
    require(controller.cancelTask(independentRetry), controller.errorMessage());

    // 上一批次的生成候选和失败后的剧本修订都使对应镜头需要重新确认。
    for (const QVariant& shot : projects.shots()) {
        require(projects.setShotContentStatus(shot.toMap().value(QStringLiteral("id")).toString(),
                                              QStringLiteral("confirmed")),
                projects.errorMessage());
    }
    adapter->remainRunning = true;
    const QVariantMap cancelBatch = controller.prepareBatch(sceneId, profileId, batchInputs,
                                                             {}, true);
    const QString cancelBatchId = cancelBatch.value(QStringLiteral("taskId")).toString();
    require(!cancelBatchId.isEmpty(), controller.errorMessage());
    require(controller.submitPreparedBatch(cancelBatchId), controller.errorMessage());
    require(projects.aiGenerationBusy() && !projects.closeProject(),
            QStringLiteral("视频批次运行期间允许关闭作品。"));
    require(controller.cancelBatch(cancelBatchId), controller.errorMessage());
    waitForIdle(controller);
    require(!projects.aiGenerationBusy(), QStringLiteral("视频批次取消后残留作品切换保护。"));
    require(projects.aiTask(cancelBatchId).value(QStringLiteral("status")).toString()
                == QStringLiteral("cancelled"),
            QStringLiteral("批次取消后没有保留清晰的终态。"));
    const QJsonObject cancelManifest = QJsonDocument::fromJson(
        projects.aiTask(cancelBatchId).value(QStringLiteral("contextManifestJson"))
            .toString().toUtf8()).object();
    AiVideoTaskMetadata cancelledMetadata;
    require(AiVideoTaskRecordCodec::decodeTaskMetadata(
        cancelManifest.value(QStringLiteral("videoTask")).toObject(), QStringLiteral("episode"),
        projects.aiTask(cancelBatchId).value(QStringLiteral("targetId")).toString(),
        &cancelledMetadata), QStringLiteral("已取消批次的子任务清单无法读取。"));
    for (const QString& childId : cancelledMetadata.childTaskIds) {
        require(projects.aiTask(childId).value(QStringLiteral("status")).toString()
                    == QStringLiteral("cancelled"),
                QStringLiteral("批次取消未更新尚未执行的镜头状态。"));
    }
}

void verifySelectiveContextAcrossRetryAndBatch()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建上下文范围测试目录。"));
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.path());
    MemoryCredentialStore credentials;
    AiSettingsController settings(&credentials);
    const QString profileId = settings.upsertProfile(videoProfile());
    require(!profileId.isEmpty()
                && credentials.store(profileId, QStringLiteral("fixture-secret"), nullptr)
                && settings.authorizeExternalService(profileId), settings.errorMessage());
    ProjectController projects;
    require(projects.setLibraryRoot(temporary.filePath(QStringLiteral("作品库")))
                && projects.createProject(QStringLiteral("逐项范围检查"), QString())
                && projects.createScene(), projects.errorMessage());
    const QString sceneId = projects.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(projects.createBibleItem(QStringLiteral("character"), QStringLiteral("保留角色"),
                                    QStringLiteral("保留设定内容")), projects.errorMessage());
    const QString keepId = projects.bibleItems().first().toMap().value(QStringLiteral("id")).toString();
    require(projects.createBibleItem(QStringLiteral("character"), QStringLiteral("排除角色"),
                                    QStringLiteral("待排除设定内容")), projects.errorMessage());
    QString excludedId;
    for (const QVariant& item : projects.bibleItems()) {
        const QString id = item.toMap().value(QStringLiteral("id")).toString();
        if (id != keepId) excludedId = id;
    }
    require(!excludedId.isEmpty() && projects.createScriptBlock(QStringLiteral("action"), sceneId),
            projects.errorMessage());
    const QString blockId = projects.scriptBlocks().last().toMap().value(QStringLiteral("id")).toString();
    require(projects.updateScriptBlock(blockId, QStringLiteral("action"),
                                       QStringLiteral("待排除剧本内容")), projects.errorMessage());
    for (int index = 0; index < 2; ++index) {
        require(projects.createShot(sceneId), projects.errorMessage());
        const QString id = projects.shots().last().toMap().value(QStringLiteral("id")).toString();
        require(projects.setShotBibleReference(id, keepId, true)
                    && projects.setShotBibleReference(id, excludedId, true)
                    && projects.setShotScriptBlock(id, blockId, true)
                    && projects.setShotContentStatus(id, QStringLiteral("confirmed")),
                projects.errorMessage());
    }
    const QString shotId = projects.shots().first().toMap().value(QStringLiteral("id")).toString();
    const QVariantMap options{{QStringLiteral("includeBible"), true},
        {QStringLiteral("includeScript"), true},
        {QStringLiteral("excludedSourceIds"), QStringList{excludedId, blockId}}};
    const QVariantMap inputs{{QStringLiteral("prompt"), QStringLiteral("人物回头")},
        {QStringLiteral("contextOptions"), options}};
    auto adapter = std::make_shared<FixtureVideoAdapter>();
    AiVideoGenerationController controller(&projects, &settings, &credentials,
        [adapter](const AiServiceProfile&) { return adapter; });
    const auto checkSelectedSources = [&](const QVariantMap& preview) {
        const QByteArray selected = QJsonDocument::fromVariant(
            preview.value(QStringLiteral("sources"))).toJson(QJsonDocument::Compact);
        require(selected.contains(QStringLiteral("保留设定内容").toUtf8())
                    && !selected.contains(QStringLiteral("待排除设定内容").toUtf8())
                    && !selected.contains(QStringLiteral("待排除剧本内容").toUtf8()),
                QStringLiteral("发送预览未遵守逐项资料选择。"));
    };
    const QVariantMap preview = controller.prepareTask(shotId, profileId, inputs);
    require(preview.value(QStringLiteral("valid")).toBool(), controller.errorMessage());
    checkSelectedSources(preview);
    const QString taskId = preview.value(QStringLiteral("taskId")).toString();
    adapter->failNextPoll = true;
    require(controller.submitPreparedTask(taskId), controller.errorMessage());
    waitForIdle(controller);
    require(projects.aiTask(taskId).value(QStringLiteral("status")).toString() == QStringLiteral("failed"),
            QStringLiteral("未触发用于重试验证的模拟失败。"));
    const QString retryId = controller.prepareRetry(taskId);
    require(!retryId.isEmpty(), controller.errorMessage());
    const QJsonObject retryManifest = QJsonDocument::fromJson(projects.aiTask(retryId)
        .value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(retryManifest.value(QStringLiteral("contextOptions")).toObject()
                .value(QStringLiteral("excludedSourceIds")).toVariant().toStringList()
                    == QStringList{excludedId, blockId}, QStringLiteral("重试丢失逐项排除范围。"));
    require(controller.submitPreparedTask(retryId), controller.errorMessage());
    waitForIdle(controller);
    // 单项生成后再次审核分镜，再进入批量生成的确认门槛。
    for (const QVariant& shot : projects.shots()) {
        require(projects.setShotContentStatus(shot.toMap().value(QStringLiteral("id")).toString(),
                                              QStringLiteral("confirmed")), projects.errorMessage());
    }
    const QVariantMap batch = controller.prepareBatch(sceneId, profileId, inputs, {}, true);
    require(batch.value(QStringLiteral("valid")).toBool(), controller.errorMessage());
    const QVariantList children = batch.value(QStringLiteral("children")).toList();
    require(children.size() == 2, QStringLiteral("批次没有包含两个已确认镜头。"));
    for (const QVariant& child : children) checkSelectedSources(child.toMap());
    require(controller.submitPreparedBatch(batch.value(QStringLiteral("taskId")).toString()),
            controller.errorMessage());
    waitForIdle(controller);
    require(adapter->submitCount.load() == 4 && adapter->includedContextCount.load() == 4
                && adapter->excludedContextCount.load() == 0,
            QStringLiteral("单项、重试或批量实际发送了排除内容，或遗漏保留资料。"));
}

void verifyReviewDuringBatchFinalization(bool cancelRemaining)
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建批量审核测试目录。"));
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, temporary.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, temporary.path());
    MemoryCredentialStore credentials;
    AiSettingsController settings(&credentials);
    const QString profileId = settings.upsertProfile(videoProfile());
    require(!profileId.isEmpty()
                && credentials.store(profileId, QStringLiteral("fixture-secret"), nullptr)
                && settings.authorizeExternalService(profileId), settings.errorMessage());
    ProjectController projects;
    require(projects.setLibraryRoot(temporary.filePath(QStringLiteral("作品库")))
                && projects.createProject(QStringLiteral("边生成边审核"), {})
                && projects.createScene(), projects.errorMessage());
    const QString sceneId = projects.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(projects.createShot(sceneId) && projects.createShot(sceneId), projects.errorMessage());
    for (const QVariant& shot : projects.shots()) {
        require(projects.setShotContentStatus(shot.toMap().value(QStringLiteral("id")).toString(),
                                              QStringLiteral("confirmed")), projects.errorMessage());
    }
    auto adapter = std::make_shared<FixtureVideoAdapter>();
    adapter->heldShotId = projects.shots().last().toMap().value(QStringLiteral("id")).toString();
    AiVideoGenerationController controller(&projects, &settings, &credentials,
        [adapter](const AiServiceProfile&) { return adapter; });
    const QVariantMap batch = controller.prepareBatch(sceneId, profileId,
        {{QStringLiteral("prompt"), QStringLiteral("角色停在门口")},
         {QStringLiteral("contextOptions"), QVariantMap{}}}, {}, true);
    require(batch.value(QStringLiteral("valid")).toBool(), controller.errorMessage());
    const QString batchId = batch.value(QStringLiteral("taskId")).toString();
    const QVariantList children = batch.value(QStringLiteral("children")).toList();
    require(children.size() == 2, QStringLiteral("审核测试需要两个镜头。"));
    const QString firstTaskId = children.first().toMap().value(QStringLiteral("taskId")).toString();
    const QString secondTaskId = children.last().toMap().value(QStringLiteral("taskId")).toString();
    require(controller.submitPreparedBatch(batchId), controller.errorMessage());
    // 等待第二项真实进入模拟服务运行态，用户此时审核第一项已经保存的结果。
    QEventLoop runningLoop;
    QTimer pollingTimer;
    QObject::connect(&pollingTimer, &QTimer::timeout, &runningLoop, [&] {
        if (adapter->heldPollCount.load() > 0) runningLoop.quit();
    });
    pollingTimer.start(10);
    QTimer::singleShot(10000, &runningLoop, &QEventLoop::quit);
    runningLoop.exec();
    pollingTimer.stop();
    require(adapter->heldPollCount.load() > 0 && adapter->submitCount.load() == 2
                && projects.aiTask(secondTaskId).value(QStringLiteral("status")).toString()
                    == QStringLiteral("running"), QStringLiteral("第二个镜头未进入预期的运行态。"));
    const QVariantList candidates = projects.aiVideoCandidates(firstTaskId);
    require(candidates.size() == 1, QStringLiteral("批量运行期间无法查看已完成候选。"));
    const QString candidateId = candidates.first().toMap().value(QStringLiteral("id")).toString();
    require(projects.setAiVideoCandidateReviewStatus(firstTaskId, candidateId,
                                                     QStringLiteral("rejected")), projects.errorMessage());
    if (cancelRemaining) require(controller.cancelBatch(batchId), controller.errorMessage());
    else adapter->releaseHeldShot = true;
    waitForIdle(controller);
    const QVariantMap completedBatch = projects.aiTask(batchId);
    const QString expectedStatus = cancelRemaining ? QStringLiteral("partial_success")
                                                  : QStringLiteral("succeeded");
    const QString expectedGenerated = cancelRemaining ? QStringLiteral("生成成功 1")
                                                      : QStringLiteral("生成成功 2");
    require(completedBatch.value(QStringLiteral("status")).toString() == expectedStatus,
            QStringLiteral("拒绝已完成候选被错误统计为生成失败；预期 %1，实际 %2。")
                .arg(expectedStatus, completedBatch.value(QStringLiteral("status")).toString()));
    const QString batchSummary = completedBatch.value(QStringLiteral("errorMessage")).toString();
    require(batchSummary.contains(expectedGenerated)
                && batchSummary.contains(QStringLiteral("服务失败 0"))
                && batchSummary.contains(QStringLiteral("取消 %1").arg(cancelRemaining ? 1 : 0))
                && batchSummary.contains(QStringLiteral("候选被拒绝 1"))
                && projects.aiTask(firstTaskId).value(QStringLiteral("status")).toString()
                    == QStringLiteral("rejected")
                && !projects.aiVideoCandidateUrl(firstTaskId, candidateId).isEmpty(),
            QStringLiteral("批次汇总改写了审核决定、丢失候选或报告虚假服务失败。"));
    if (cancelRemaining) {
        require(projects.aiTask(secondTaskId).value(QStringLiteral("status")).toString()
                    == QStringLiteral("cancelled") && adapter->cancelCount.load() == 1,
                QStringLiteral("取消批次没有停止仍在运行的第二项。"));
    } else {
        const QVariantList remaining = projects.aiVideoCandidates(secondTaskId);
        require(remaining.size() == 1 && remaining.first().toMap()
                    .value(QStringLiteral("reviewStatus")).toString() == QStringLiteral("pending_review"),
                QStringLiteral("批次结束后第二项没有保留为待审核候选。"));
    }
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    try {
        verifyPreviewAndLifecycle();
        verifySelectiveContextAcrossRetryAndBatch();
        verifyReviewDuringBatchFinalization(false);
        verifyReviewDuringBatchFinalization(true);
        std::cout << "PASS: video generation lifecycle, stale-input guard, batch queue and retry\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "FAIL: " << exception.what() << '\n';
        return 1;
    }
}
