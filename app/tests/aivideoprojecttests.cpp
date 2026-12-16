#include "../src/project/projectcontroller.h"
#include "../src/ai/aivideotaskrecordcodec.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QImage>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>

#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;

namespace {

void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

QString newId()
{
    return QUuid::createUuid().toString(QUuid::WithoutBraces);
}

void verifyCandidateLifecycle()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建视频候选测试目录。"));
    ProjectController controller;
    require(controller.setLibraryRoot(QDir(temporary.path()).filePath(QStringLiteral("作品库")))
                && controller.createProject(QStringLiteral("视频候选验证"), QString())
                && controller.createScene(), controller.errorMessage());
    const QString sceneId = controller.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId), controller.errorMessage());
    const QVariantMap shot = controller.shots().first().toMap();
    const QString shotId = shot.value(QStringLiteral("id")).toString();
    const QString episodeId = controller.currentEpisodeId();
    const QString projectId = controller.currentProjectId();
    const QString batchId = newId();
    const QString projectPath = controller.currentProjectPath();

    const QJsonObject videoTask = sceneforge::ai::AiVideoTaskRecordCodec::encodeTaskMetadata({
        1, QStringLiteral("single"), batchId, {}, shotId, {}});
    const QJsonObject manifest{
        {QStringLiteral("projectId"), projectId},
        {QStringLiteral("episodeId"), episodeId},
        {QStringLiteral("videoTask"), videoTask}
    };
    const QString createdTaskId = controller.prepareAiTask({
        {QStringLiteral("operation"), QStringLiteral("video_generate")},
        {QStringLiteral("targetType"), QStringLiteral("shot")},
        {QStringLiteral("targetId"), shotId},
        {QStringLiteral("targetTitle"), shot.value(QStringLiteral("title")).toString()},
        {QStringLiteral("serviceId"), newId()},
        {QStringLiteral("serviceName"), QStringLiteral("模拟服务")},
        {QStringLiteral("endpoint"), QStringLiteral("https://video.example/v1")},
        {QStringLiteral("model"), QStringLiteral("video-model")},
        {QStringLiteral("contextManifestJson"),
         QString::fromUtf8(QJsonDocument(manifest).toJson(QJsonDocument::Compact))},
        {QStringLiteral("requestText"), QStringLiteral("生成雨夜转身镜头")}
    });
    require(!createdTaskId.isEmpty() && controller.setAiTaskRunning(createdTaskId),
            controller.errorMessage());

    QList<sceneforge::ai::AiVideoCandidatePayload> payloads;
    for (int index = 0; index < 2; ++index) {
        sceneforge::ai::AiVideoCandidatePayload candidate;
        candidate.providerCandidateId = QStringLiteral("remote-%1").arg(index + 1);
        candidate.format = QStringLiteral("mp4");
        candidate.mimeType = QStringLiteral("video/mp4");
        candidate.content = QByteArray(4, '\0') + QByteArrayLiteral("ftypisomfake-%1")
            .replace("%1", QByteArray::number(index));
        candidate.durationMilliseconds = 8000 + index * 100;
        candidate.audioStatus = QStringLiteral("unknown");
        candidate.metadata.insert(QStringLiteral("resolution"), QStringLiteral("720p"));
        candidate.metadata.insert(QStringLiteral("authorizationToken"), QStringLiteral("must-not-persist"));
        payloads.append(candidate);
    }
    QString error;
    const QString assetDirectory = QDir(projectPath).filePath(
        QStringLiteral("media/originals/shot-assets"));
    require(!QFileInfo::exists(assetDirectory)
                && QDir().mkpath(QFileInfo(assetDirectory).absolutePath()),
            QStringLiteral("无法准备媒体存储故障注入目录。"));
    QFile storageBlocker(assetDirectory);
    const bool blockerWritten = storageBlocker.open(QIODevice::WriteOnly)
        && storageBlocker.write("blocked") == 7;
    storageBlocker.close();
    require(blockerWritten, QStringLiteral("无法准备媒体存储目标不可用的测试条件。"));
    require(!controller.saveAiVideoCandidates(createdTaskId, payloads, &error)
                && !error.isEmpty()
                && controller.aiVideoCandidates(createdTaskId).isEmpty()
                && controller.aiTask(createdTaskId).value(QStringLiteral("status")).toString()
                       == QStringLiteral("running")
                && controller.shots().first().toMap()
                       .value(QStringLiteral("mediaAssets")).toList().isEmpty(),
            QStringLiteral("媒体存储不可用时仍留下了部分候选或镜头关联。"));
    require(storageBlocker.remove(), QStringLiteral("无法清理媒体存储故障注入文件。"));
    require(controller.saveAiVideoCandidates(createdTaskId, payloads, &error), error);
    const QVariantList candidates = controller.aiVideoCandidates(createdTaskId);
    require(candidates.size() == 2
                && candidates.first().toMap().value(QStringLiteral("reviewStatus")).toString()
                       == QStringLiteral("pending_review"),
            QStringLiteral("视频候选未以待审核状态保存。"));
    require(!candidates.first().toMap().value(QStringLiteral("metadata")).toMap()
                 .contains(QStringLiteral("authorizationToken")),
            QStringLiteral("供应商敏感元数据被保存进候选。"));
    require(controller.shots().first().toMap().value(QStringLiteral("mediaAssets")).toList().size()
                == 2,
            QStringLiteral("视频候选没有关联到稳定镜头。"));

    const QString firstCandidateId = candidates.at(0).toMap()
                                         .value(QStringLiteral("id")).toString();
    const QString secondCandidateId = candidates.at(1).toMap()
                                          .value(QStringLiteral("id")).toString();
    require(!controller.aiVideoCandidateUrl(createdTaskId, firstCandidateId).isEmpty(),
            QStringLiteral("已保存候选没有可校验的本地预览路径。"));
    require(controller.setAiVideoCandidateContinuityReview(createdTaskId, firstCandidateId,
                QStringLiteral("本场为数年后，主角年龄和服装变化是有意安排。")),
            controller.errorMessage());
    QVariantMap continuityCandidate = controller.aiVideoCandidates(createdTaskId).first().toMap();
    QVariantMap continuityReview = continuityCandidate.value(QStringLiteral("metadata"))
        .toMap().value(QStringLiteral("continuityReview")).toMap();
    require(continuityCandidate.value(QStringLiteral("reviewStatus")).toString()
                == QStringLiteral("pending_review")
                && continuityReview.value(QStringLiteral("status")).toString()
                    == QStringLiteral("intentional_change")
                && continuityReview.value(QStringLiteral("reason")).toString()
                    == QStringLiteral("本场为数年后，主角年龄和服装变化是有意安排。")
                && !continuityReview.value(QStringLiteral("reviewedAt")).toString().isEmpty(),
            QStringLiteral("记录有意连续性变化时修改了候选审核状态，或原因未持久化。"));
    require(!controller.setAiVideoCandidateContinuityReview(createdTaskId, firstCandidateId,
                QString(2001, QLatin1Char('x')))
                && controller.aiVideoCandidates(createdTaskId).first().toMap()
                       .value(QStringLiteral("metadata")).toMap()
                       .value(QStringLiteral("continuityReview")).toMap()
                       .value(QStringLiteral("reason")).toString()
                    == QStringLiteral("本场为数年后，主角年龄和服装变化是有意安排。"),
            QStringLiteral("超长有意变化说明被接受，或失败时覆盖了既有说明。"));
    require(controller.setAiVideoCandidateReviewStatus(
                createdTaskId, firstCandidateId, QStringLiteral("accepted"))
                && controller.setAiVideoCandidateReviewStatus(
                    createdTaskId, secondCandidateId, QStringLiteral("accepted")),
            controller.errorMessage());
    const QVariantList reviewed = controller.aiVideoCandidates(createdTaskId);
    require(reviewed.at(0).toMap().value(QStringLiteral("reviewStatus")).toString()
                == QStringLiteral("alternate")
                && reviewed.at(1).toMap().value(QStringLiteral("reviewStatus")).toString()
                       == QStringLiteral("accepted"),
            QStringLiteral("接受新候选时没有保留原候选作为可恢复版本。"));

    require(controller.setAiVideoCandidatePartialReference(createdTaskId, firstCandidateId,
                {QStringLiteral("character"), QStringLiteral("action")},
                QStringLiteral("只参考人物转身动作，不参考背景。")),
            controller.errorMessage());
    const QVariantList shotMediaAfterPartialReference = controller.shots().first().toMap()
        .value(QStringLiteral("mediaAssets")).toList();
    const QVariantMap firstReviewedCandidate = controller.aiVideoCandidates(createdTaskId)
        .first().toMap();
    const QVariantMap partialReference = firstReviewedCandidate.value(QStringLiteral("metadata"))
        .toMap().value(QStringLiteral("partialReference")).toMap();
    require(firstReviewedCandidate.value(QStringLiteral("reviewStatus")).toString()
                == QStringLiteral("alternate")
                && partialReference.value(QStringLiteral("aspectKeys")).toStringList()
                    == QStringList{QStringLiteral("character"), QStringLiteral("action")}
                && partialReference.value(QStringLiteral("guidance")).toString()
                    == QStringLiteral("只参考人物转身动作，不参考背景。"),
            QStringLiteral("候选局部参考范围或补充说明未保存。"));
    require(controller.aiVideoCandidates(createdTaskId).at(1).toMap()
                .value(QStringLiteral("reviewStatus")).toString() == QStringLiteral("accepted")
                && shotMediaAfterPartialReference.size() == 2
                && controller.shots().first().toMap().value(QStringLiteral("mediaAssets"))
                       .toList().size() == 2,
            QStringLiteral("局部采用意外改动了正式候选状态或镜头媒体关联。"));
    require(!controller.setAiVideoCandidatePartialReference(createdTaskId, firstCandidateId,
                {QStringLiteral("character"), QStringLiteral("character")}, QString()),
            QStringLiteral("重复的局部参考范围被接受。"));
    require(controller.aiVideoCandidates(createdTaskId).first().toMap()
                .value(QStringLiteral("metadata")).toMap()
                .value(QStringLiteral("partialReference")).toMap()
                .value(QStringLiteral("guidance")).toString()
                    == QStringLiteral("只参考人物转身动作，不参考背景。"),
            QStringLiteral("拒绝无效局部参考时覆盖了原有设置。"));
    require(controller.setAiVideoCandidatePartialReference(createdTaskId, firstCandidateId,
                {}, QString()),
            controller.errorMessage());
    require(!controller.aiVideoCandidates(createdTaskId).first().toMap()
                 .value(QStringLiteral("metadata")).toMap()
                 .contains(QStringLiteral("partialReference")),
            QStringLiteral("清除局部参考设置失败。"));
    require(controller.setAiVideoCandidatePartialReference(createdTaskId, firstCandidateId,
                {QStringLiteral("character"), QStringLiteral("action")},
                QStringLiteral("只参考人物转身动作，不参考背景。")),
            controller.errorMessage());

    const QString firstMediaAssetId = firstReviewedCandidate
        .value(QStringLiteral("mediaAssetId")).toString();
    QVariantMap partialReferenceOption;
    for (const QVariant& value : controller.videoGenerationReferenceOptions()) {
        const QVariantMap option = value.toMap();
        if (option.value(QStringLiteral("id")).toString() == firstMediaAssetId) {
            partialReferenceOption = option;
            break;
        }
    }
    require(partialReferenceOption.value(QStringLiteral("referenceRole")).toString()
                == QStringLiteral("partial_visual_reference:character,action")
                && partialReferenceOption.value(QStringLiteral("partialReferenceGuidance"))
                       .toString() == QStringLiteral("只参考人物转身动作，不参考背景。"),
            QStringLiteral("候选局部参考范围没有暴露给后续生成输入。"));
    const QVariantMap referenceSnapshot = controller.videoGenerationSnapshot(shotId, {
        {QStringLiteral("includeShot"), true},
        {QStringLiteral("referenceAssetIds"), QStringList{firstMediaAssetId}}});
    const QVariantList snapshotReferences = referenceSnapshot.value(QStringLiteral("baseline"))
        .toMap().value(QStringLiteral("references")).toList();
    require(referenceSnapshot.value(QStringLiteral("valid")).toBool()
                && snapshotReferences.size() == 1
                && snapshotReferences.first().toMap()
                       .value(QStringLiteral("partialReferenceAspects")).toStringList()
                       == QStringList{QStringLiteral("character"), QStringLiteral("action")},
            QStringLiteral("局部参考说明没有进入下一次生成的发送快照。"));
    const QList<sceneforge::ai::AiVideoReference> scopedReferences =
        controller.videoGenerationReferences({firstMediaAssetId}, &error);
    require(error.isEmpty() && scopedReferences.size() == 1
                && scopedReferences.first().role
                    == QStringLiteral("partial_visual_reference:character,action"),
            QStringLiteral("局部参考用途没有进入服务请求的素材角色。"));

    require(controller.closeProject(), controller.errorMessage());
    require(controller.openProject(projectPath), controller.errorMessage());
    require(controller.aiVideoCandidates(createdTaskId).size() == 2,
            QStringLiteral("重新打开作品后视频候选没有恢复。"));
    const QVariantList reusable = controller.videoGenerationReferenceOptions();
    require(reusable.size() >= 2,
            QStringLiteral("已审核视频候选没有提供给后续镜头作为可选参考。"));
    const QVariantMap restoredPartial = controller.aiVideoCandidates(createdTaskId)
        .first().toMap().value(QStringLiteral("metadata")).toMap()
        .value(QStringLiteral("partialReference")).toMap();
    require(restoredPartial.value(QStringLiteral("guidance")).toString()
                == QStringLiteral("只参考人物转身动作，不参考背景。"),
            QStringLiteral("重开作品后候选局部参考说明没有恢复。"));
    continuityReview = controller.aiVideoCandidates(createdTaskId).first().toMap()
        .value(QStringLiteral("metadata")).toMap()
        .value(QStringLiteral("continuityReview")).toMap();
    require(continuityReview.value(QStringLiteral("reason")).toString()
                == QStringLiteral("本场为数年后，主角年龄和服装变化是有意安排。"),
            QStringLiteral("重开作品后人工连续性意图没有恢复。"));
    const QString manifestBefore = controller.aiTask(createdTaskId)
        .value(QStringLiteral("contextManifestJson")).toString();
    require(!controller.updateVideoTaskManifest(createdTaskId, QJsonObject{}),
            QStringLiteral("候选任务状态已完成时仍允许编辑发送快照。"));
    require(controller.aiTask(createdTaskId).value(QStringLiteral("contextManifestJson"))
                .toString() == manifestBefore,
            QStringLiteral("拒绝无效任务快照时改写了作品数据。"));
}

void verifyCrossEpisodeReferencePreview()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建跨集参考预览测试目录。"));
    QImage image(32, 24, QImage::Format_RGB32);
    image.fill(Qt::darkBlue);
    const QString imageFile = temporary.filePath(QStringLiteral("角色参考.png"));
    require(image.save(imageFile), QStringLiteral("无法创建参考图片样例。"));
    ProjectController controller;
    require(controller.setLibraryRoot(temporary.filePath(QStringLiteral("作品库")))
                && controller.createProject(QStringLiteral("跨集参考"), {}, QStringLiteral("series"))
                && controller.createScene(), controller.errorMessage());
    const QString sceneId = controller.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createVisualReference(sceneId), controller.errorMessage());
    const QString referenceId = controller.visualReferences().first().toMap()
                                    .value(QStringLiteral("id")).toString();
    require(controller.importVisualImage(controller.visualReferenceSnapshot(referenceId),
                                          QUrl::fromLocalFile(imageFile), {}), controller.errorMessage());
    const QVariantMap sourceSnapshot = controller.visualReferenceSnapshot(referenceId);
    const QString assetId = sourceSnapshot.value(QStringLiteral("reference")).toMap()
        .value(QStringLiteral("assets")).toList().first().toMap().value(QStringLiteral("id")).toString();
    const QUrl firstPreview = controller.visualImageUrl(referenceId, assetId);
    require(!firstPreview.isEmpty() && controller.createEpisode(QStringLiteral("第二集")),
            controller.errorMessage());
    const QString secondEpisodeId = controller.currentEpisodeId();
    const QVariantList choices = controller.videoGenerationReferenceOptions();
    require(choices.size() == 1 && choices.first().toMap().value(QStringLiteral("id")).toString() == assetId
                && controller.visualImageUrl(referenceId, assetId) == firstPreview
                && controller.currentEpisodeId() == secondEpisodeId,
            QStringLiteral("跨集图片可选却不能预览，或预览切换了用户正在编辑的剧集。"));
    require(controller.visualImageUrl(newId(), assetId).isEmpty()
                && controller.visualImageUrl(referenceId, newId()).isEmpty()
                && !controller.updateVisualImage(sourceSnapshot, assetId,
                    {{QStringLiteral("status"), QStringLiteral("accepted")}}),
            QStringLiteral("跨集只读预览放宽了身份校验或允许旧编辑窗口写入。"));
    const QString projectPath = controller.currentProjectPath();
    QEventLoop saveLoop;
    QObject::connect(&controller, &ProjectController::saveStatusChanged, &saveLoop, [&] {
        if (controller.saveStatus() == QStringLiteral("saved")
            || controller.saveStatus() == QStringLiteral("failed")) saveLoop.quit();
    });
    QTimer::singleShot(5000, &saveLoop, &QEventLoop::quit);
    controller.retrySave();
    if (controller.saveStatus() != QStringLiteral("saved")) saveLoop.exec();
    require(controller.saveStatus() == QStringLiteral("saved"), controller.errorMessage());
    require(controller.closeProject() && controller.openProject(projectPath)
                && controller.selectEpisode(secondEpisodeId)
                && controller.visualImageUrl(referenceId, assetId) == firstPreview,
            controller.errorMessage());
    require(controller.closeProject()
                && controller.createProject(QStringLiteral("另一作品"), {})
                && controller.visualImageUrl(referenceId, assetId).isEmpty(),
            QStringLiteral("切换作品后仍可解析上一作品的图片身份。"));
}

void verifyAtomicBatchLifecycle()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建视频批次测试目录。"));
    ProjectController controller;
    require(controller.setLibraryRoot(QDir(temporary.path()).filePath(QStringLiteral("作品库")))
                && controller.createProject(QStringLiteral("视频批次验证"), QString())
                && controller.createScene(), controller.errorMessage());
    const QString sceneId = controller.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId) && controller.createShot(sceneId),
            controller.errorMessage());
    const QVariantList shots = controller.shots();
    const QString firstShotId = shots.at(0).toMap().value(QStringLiteral("id")).toString();
    const QString secondShotId = shots.at(1).toMap().value(QStringLiteral("id")).toString();
    const QString episodeId = controller.currentEpisodeId();
    const QString projectId = controller.currentProjectId();
    const QString batchId = newId();
    const QString parentId = newId();
    const QString firstChildId = newId();
    const QString secondChildId = newId();
    const auto taskValues = [&](const QString& selectedSecondShot) {
        const QJsonObject parentManifest{
            {QStringLiteral("projectId"), projectId},
            {QStringLiteral("episodeId"), episodeId},
            {QStringLiteral("targetTitle"), QStringLiteral("整集镜头")},
            {QStringLiteral("videoTask"), sceneforge::ai::AiVideoTaskRecordCodec::encodeTaskMetadata({
                1, QStringLiteral("batch"), batchId, {}, {}, {firstChildId, secondChildId}})}};
        const QJsonObject firstManifest{
            {QStringLiteral("projectId"), projectId},
            {QStringLiteral("episodeId"), episodeId},
            {QStringLiteral("videoTask"), sceneforge::ai::AiVideoTaskRecordCodec::encodeTaskMetadata({
                1, QStringLiteral("shot"), batchId, parentId, firstShotId, {}})}};
        const QJsonObject secondManifest{
            {QStringLiteral("projectId"), projectId},
            {QStringLiteral("episodeId"), episodeId},
            {QStringLiteral("videoTask"), sceneforge::ai::AiVideoTaskRecordCodec::encodeTaskMetadata({
                1, QStringLiteral("shot"), batchId, parentId, selectedSecondShot, {}})}};
        const auto values = [](const QString& id, const QString& type, const QString& targetId,
                               const QString& title, const QJsonObject& manifest) {
            return QVariantMap{
                {QStringLiteral("taskId"), id},
                {QStringLiteral("operation"), QStringLiteral("video_generate")},
                {QStringLiteral("targetType"), type}, {QStringLiteral("targetId"), targetId},
                {QStringLiteral("targetTitle"), title}, {QStringLiteral("serviceId"), newId()},
                {QStringLiteral("serviceName"), QStringLiteral("模拟服务")},
                {QStringLiteral("endpoint"), QStringLiteral("https://video.example/v1")},
                {QStringLiteral("model"), QStringLiteral("video-model")},
                {QStringLiteral("contextManifestJson"), QString::fromUtf8(
                    QJsonDocument(manifest).toJson(QJsonDocument::Compact))},
                {QStringLiteral("requestText"), QStringLiteral("逐镜头请求")}};
        };
        return QVariantList{
            values(parentId, QStringLiteral("episode"), episodeId,
                   QStringLiteral("整集镜头"), parentManifest),
            values(firstChildId, QStringLiteral("shot"), firstShotId,
                   QStringLiteral("镜头一"), firstManifest),
            values(secondChildId, QStringLiteral("shot"), selectedSecondShot,
                   QStringLiteral("镜头二"), secondManifest)};
    };

    const QVariantList tasks = taskValues(secondShotId);
    const QVariantList saved = controller.prepareAiVideoTaskBatch(tasks);
    require(saved.size() == 3 && saved.first().toString() == parentId,
            controller.errorMessage().isEmpty() ? QStringLiteral("视频批次没有一次性创建父子任务。")
                                                 : controller.errorMessage());
    const int countBeforeInvalidAttempt = controller.aiGenerationTasks().size();
    require(controller.prepareAiVideoTaskBatch(taskValues(firstShotId)).isEmpty()
                && controller.aiGenerationTasks().size() == countBeforeInvalidAttempt,
            QStringLiteral("无效的重复镜头批次留下了部分任务记录。"));
    require(controller.updateAiVideoBatchStatus(parentId, QStringLiteral("running"))
                && controller.updateAiVideoBatchStatus(parentId, QStringLiteral("partial_success"),
                    QStringLiteral("一个镜头成功，另一个需要重试。")),
            controller.errorMessage());
    require(controller.aiTask(parentId).value(QStringLiteral("status")).toString()
                == QStringLiteral("partial_success"),
            QStringLiteral("批次部分成功状态没有保存。"));
    const QString path = controller.currentProjectPath();
    require(controller.closeProject() && controller.openProject(path), controller.errorMessage());
    require(controller.aiTask(parentId).value(QStringLiteral("status")).toString()
                == QStringLiteral("partial_success"),
            QStringLiteral("重新打开作品后批次汇总状态未恢复。"));
    require(!controller.previewSendRecordCleanup({firstChildId}).value("ready").toBool(),
            QStringLiteral("待发送子任务不应被清理。"));
    require(controller.cancelAiTask(firstChildId) && controller.cancelAiTask(secondChildId), controller.errorMessage());
    const auto cleanup = controller.previewSendRecordCleanup({firstChildId});
    require(cleanup.value("ready").toBool() && cleanup.value("taskIds").toStringList().size() == 3,
            QStringLiteral("清理一个视频子任务时未完整列出父任务和同批子任务。"));
    require(controller.clearSendRecords(cleanup, true), controller.errorMessage());
    require(controller.aiTask(parentId).isEmpty() && controller.aiTask(secondChildId).isEmpty(),
            QStringLiteral("清理视频批次留下孤立记录。"));
}

void verifyInterruptedBatchRecovery()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建视频批次恢复目录。"));
    ProjectController controller;
    require(controller.setLibraryRoot(QDir(temporary.path()).filePath(QStringLiteral("作品库")))
                && controller.createProject(QStringLiteral("中断批次验证"), QString())
                && controller.createScene() && controller.createShot(controller.scenes().first()
                    .toMap().value(QStringLiteral("id")).toString()),
            QStringLiteral("中断批次测试作品初始化失败：%1").arg(controller.errorMessage()));
    const QString episodeId = controller.currentEpisodeId();
    const QString projectId = controller.currentProjectId();
    const QString shotId = controller.shots().first().toMap()
                               .value(QStringLiteral("id")).toString();
    const QString batchId = newId();
    const QString parentId = newId();
    const QString childId = newId();
    const auto task = [&](const QString& id, const QString& type, const QString& target,
                          const QJsonObject& manifest) {
        return QVariantMap{{QStringLiteral("taskId"), id},
            {QStringLiteral("operation"), QStringLiteral("video_generate")},
            {QStringLiteral("targetType"), type}, {QStringLiteral("targetId"), target},
            {QStringLiteral("targetTitle"), QStringLiteral("测试目标")},
            {QStringLiteral("serviceId"), newId()},
            {QStringLiteral("serviceName"), QStringLiteral("未核验服务")},
            {QStringLiteral("endpoint"), QStringLiteral("https://video.example/v1")},
            {QStringLiteral("model"), QStringLiteral("video-model")},
            {QStringLiteral("contextManifestJson"), QString::fromUtf8(
                QJsonDocument(manifest).toJson(QJsonDocument::Compact))},
            {QStringLiteral("requestText"), QStringLiteral("待人工确认的视频任务")}};
    };
    const QJsonObject parentManifest{
        {QStringLiteral("projectId"), projectId},
        {QStringLiteral("episodeId"), episodeId},
        {QStringLiteral("videoTask"), sceneforge::ai::AiVideoTaskRecordCodec::encodeTaskMetadata({
            1, QStringLiteral("batch"), batchId, {}, {}, {childId}})}};
    const QJsonObject childManifest{
        {QStringLiteral("projectId"), projectId},
        {QStringLiteral("episodeId"), episodeId},
        {QStringLiteral("videoTask"), sceneforge::ai::AiVideoTaskRecordCodec::encodeTaskMetadata({
            1, QStringLiteral("shot"), batchId, parentId, shotId, {}})}};
    const QVariantList created = controller.prepareAiVideoTaskBatch({
        task(parentId, QStringLiteral("episode"), episodeId, parentManifest),
        task(childId, QStringLiteral("shot"), shotId, childManifest)});
    require(created.size() == 2,
            QStringLiteral("中断批次父子任务创建失败（%1 项）：%2")
                .arg(created.size()).arg(controller.errorMessage()));
    require(controller.updateAiVideoBatchStatus(parentId, QStringLiteral("running")),
            QStringLiteral("中断批次父任务启动失败：%1").arg(controller.errorMessage()));
    const QString path = controller.currentProjectPath();
    require(controller.closeProject() && controller.openProject(path),
            QStringLiteral("中断批次测试重新打开失败：%1").arg(controller.errorMessage()));
    require(controller.aiTask(parentId).value(QStringLiteral("status")).toString()
                == QStringLiteral("interrupted")
                && controller.aiTask(childId).value(QStringLiteral("status")).toString()
                    == QStringLiteral("interrupted"),
            QStringLiteral("应用重开后中断批次的未发送镜头仍显示为待确认。"));
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    try {
        verifyCandidateLifecycle();
        verifyCrossEpisodeReferencePreview();
        verifyAtomicBatchLifecycle();
        verifyInterruptedBatchRecovery();
        std::cout << "PASS: generated video candidates remain separate and recoverable\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << "FAIL: " << exception.what() << '\n';
        return 1;
    }
}
