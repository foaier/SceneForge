#include "../src/project/projectcontroller.h"
#include "../src/ai/aicredentialstore.h"
#include "../src/ai/aigenerationcontroller.h"
#include "../src/ai/aisettingscontroller.h"
#include "../src/ai/aiserviceprofile.h"

#include <QCoreApplication>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QHash>
#include <QTemporaryDir>
#include <QUuid>

#include <iostream>
#include <stdexcept>

namespace {

using sceneforge::project::ProjectController;

class MemoryCredentialStore final : public sceneforge::ai::AiCredentialStore {
public:
    bool store(const QString& profileId, const QString& secret, QString*) override
    { m_values.insert(profileId, secret); return true; }
    bool retrieve(const QString& profileId, QString* secret, QString*) const override
    {
        const auto found = m_values.constFind(profileId);
        if (found == m_values.cend()) return false;
        *secret = *found;
        return true;
    }
    bool remove(const QString& profileId, QString*) override
    { return m_values.remove(profileId) > 0; }
    bool contains(const QString& profileId) const override
    { return m_values.contains(profileId); }
private:
    QHash<QString, QString> m_values;
};

void require(bool condition, const QString& message)
{
    if (!condition) throw std::runtime_error(message.toStdString());
}

QString storyboardCandidate(const QString& sceneId,
                            const QString& targetShotId,
                            const QString& title,
                            const QString& sourceBlockId,
                            bool selected)
{
    QJsonArray sources;
    if (!sourceBlockId.isEmpty()) sources.append(sourceBlockId);
    const QJsonObject design{
        {QStringLiteral("shotSize"), QStringLiteral("中景")},
        {QStringLiteral("composition"), QStringLiteral("人物偏左，留出视线空间")},
        {QStringLiteral("cameraAngle"), QStringLiteral("平视")},
        {QStringLiteral("cameraMovement"), QStringLiteral("缓慢推近")},
        {QStringLiteral("subject"), QStringLiteral("主角")},
        {QStringLiteral("action"), QStringLiteral("抬头望向门外")},
        {QStringLiteral("emotion"), QStringLiteral("犹豫")},
        {QStringLiteral("soundNotes"), QStringLiteral("远处脚步声")},
        {QStringLiteral("durationSeconds"), 3.5}
    };
    return QString::fromUtf8(QJsonDocument(QJsonObject{
        {QStringLiteral("format"), QStringLiteral("sceneforge.storyboard-candidates.v1")},
        {QStringLiteral("shots"), QJsonArray{QJsonObject{
            {QStringLiteral("sceneId"), sceneId},
            {QStringLiteral("targetShotId"), targetShotId},
            {QStringLiteral("title"), title},
            {QStringLiteral("description"), QStringLiteral("角色停在門口，回头看向屋内。")},
            {QStringLiteral("design"), design},
            {QStringLiteral("sourceBlockIds"), sources},
            {QStringLiteral("selected"), selected}
        }}}
    }).toJson(QJsonDocument::Compact));
}

struct Fixture final {
    QTemporaryDir directory;
    ProjectController controller;
    QString episodeId;
    QString sceneId;
    QString blockId;
    QString existingShotId;
    QString projectPath;

    Fixture()
    {
        require(directory.isValid(), QStringLiteral("无法创建分镜测试目录。"));
        require(controller.setLibraryRoot(QDir(directory.path()).filePath(QStringLiteral("作品库"))),
                controller.errorMessage());
        require(controller.createProject(QStringLiteral("AI 分镜测试"), {}, QStringLiteral("series")),
                controller.errorMessage());
        episodeId = controller.currentEpisodeId();
        require(controller.createScene(), controller.errorMessage());
        sceneId = controller.scenes().first().toMap().value(QStringLiteral("id")).toString();
        blockId = controller.scriptBlocks().first().toMap().value(QStringLiteral("id")).toString();
        require(controller.setScriptBlockScene(blockId, sceneId), controller.errorMessage());
        require(controller.updateScriptBlock(blockId, QStringLiteral("action"),
                                             QStringLiteral("她停在门口，听见屋内传来脚步声。")),
                controller.errorMessage());
        require(controller.createShot(sceneId), controller.errorMessage());
        existingShotId = controller.shots().first().toMap().value(QStringLiteral("id")).toString();
        require(controller.setShotScriptBlock(existingShotId, blockId, true), controller.errorMessage());
        projectPath = controller.projects().first().toMap().value(QStringLiteral("path")).toString();
    }
};

QString prepareTask(Fixture& fixture, const QString& targetType, const QString& targetId)
{
    const QVariantMap target = fixture.controller.aiStoryboardTargetSnapshot(targetType, targetId);
    require(target.value(QStringLiteral("valid")).toBool(),
            target.value(QStringLiteral("error")).toString());
    QJsonObject manifest{
        {QStringLiteral("storyboardEpisodeId"), target.value(QStringLiteral("episodeId")).toString()},
        {QStringLiteral("storyboardSceneIds"), QJsonArray::fromVariantList(
             target.value(QStringLiteral("sceneIds")).toList())},
        {QStringLiteral("storyboardSourceBlockIds"), QJsonArray::fromVariantList(
             target.value(QStringLiteral("sourceBlockIds")).toList())},
        {QStringLiteral("storyboardExistingShotIds"), QJsonArray::fromVariantList(
             target.value(QStringLiteral("existingShotIds")).toList())},
        {QStringLiteral("storyboardTargetSnapshotSha256"),
         target.value(QStringLiteral("targetSnapshotSha256")).toString()},
        {QStringLiteral("storyboardTargetSceneId"), target.value(QStringLiteral("sceneId")).toString()}
    };
    const QString taskId = fixture.controller.prepareAiTask({
        {QStringLiteral("operation"), QStringLiteral("storyboard_generate")},
        {QStringLiteral("targetType"), targetType},
        {QStringLiteral("targetId"), targetId},
        {QStringLiteral("targetTitle"), target.value(QStringLiteral("targetTitle"))},
        {QStringLiteral("serviceId"), QStringLiteral("test-service")},
        {QStringLiteral("serviceName"), QStringLiteral("测试服务")},
        {QStringLiteral("endpoint"), QStringLiteral("http://127.0.0.1:8080/v1")},
        {QStringLiteral("model"), QStringLiteral("test-model")},
        {QStringLiteral("contextManifestJson"), QString::fromUtf8(
             QJsonDocument(manifest).toJson(QJsonDocument::Compact))},
        {QStringLiteral("systemInstruction"), QStringLiteral("按目标生成分镜草案。")},
        {QStringLiteral("requestText"), QStringLiteral("剧本来源和固定目标快照。")}
    });
    require(!taskId.isEmpty(), QStringLiteral("准备分镜任务失败：")
            + fixture.controller.errorMessage());
    require(fixture.controller.setAiTaskRunning(taskId), fixture.controller.errorMessage());
    return taskId;
}

void verifyTargetSnapshotsAndStaleProtection()
{
    Fixture fixture;
    const QString taskId = prepareTask(fixture, QStringLiteral("episode"), fixture.episodeId);
    const QString candidate = storyboardCandidate(fixture.sceneId, {},
        QStringLiteral("过期镜头"), fixture.blockId, true);
    require(fixture.controller.completeAiTask(taskId, candidate, {}), fixture.controller.errorMessage());
    require(fixture.controller.updateScriptBlock(fixture.blockId, QStringLiteral("action"),
                                                 QStringLiteral("用户后来改过的剧本。")),
            fixture.controller.errorMessage());
    const int shotCountBefore = fixture.controller.shots().size();
    require(!fixture.controller.acceptAiStoryboardCandidates(taskId, candidate),
            QStringLiteral("剧本来源变化后仍接受过期分镜候选。"));
    require(fixture.controller.shots().size() == shotCountBefore,
            QStringLiteral("过期分镜候选修改了正式镜头。"));
    require(fixture.controller.aiTask(taskId).value(QStringLiteral("status")).toString()
                == QStringLiteral("succeeded"),
            QStringLiteral("拒绝过期候选时不应伪装为已采纳。"));

    const QString cancelledTaskId = prepareTask(
        fixture, QStringLiteral("episode"), fixture.episodeId);
    require(fixture.controller.cancelAiTask(cancelledTaskId), fixture.controller.errorMessage());
    require(fixture.controller.shots().size() == shotCountBefore
                && fixture.controller.aiTask(cancelledTaskId).value(
                       QStringLiteral("status")).toString() == QStringLiteral("cancelled"),
            QStringLiteral("取消分镜任务时改动了正式镜头。"));

    const QString failedTaskId = prepareTask(
        fixture, QStringLiteral("episode"), fixture.episodeId);
    require(fixture.controller.failAiTask(failedTaskId, QStringLiteral("test_failure"),
                                          QStringLiteral("模拟服务失败。")),
            fixture.controller.errorMessage());
    require(!fixture.controller.completeAiTask(failedTaskId, candidate, {})
                && fixture.controller.shots().size() == shotCountBefore,
            QStringLiteral("失败任务的迟到结果改动了正式镜头。"));
}

void verifySelectiveEpisodeAdoptionAndReopen()
{
    Fixture fixture;
    const QString taskId = prepareTask(fixture, QStringLiteral("episode"), fixture.episodeId);
    QJsonObject candidate = QJsonDocument::fromJson(storyboardCandidate(
        fixture.sceneId, {}, QStringLiteral("候选镜头一"), fixture.blockId, true).toUtf8()).object();
    QJsonArray shots = candidate.value(QStringLiteral("shots")).toArray();
    QJsonObject first = shots.first().toObject();
    QJsonObject second = first;
    second.insert(QStringLiteral("title"), QStringLiteral("候选镜头二"));
    second.insert(QStringLiteral("selected"), false);
    shots.append(second);
    candidate.insert(QStringLiteral("shots"), shots);
    const QString candidatesJson = QString::fromUtf8(
        QJsonDocument(candidate).toJson(QJsonDocument::Compact));
    require(fixture.controller.completeAiTask(taskId, candidatesJson, {}),
            fixture.controller.errorMessage());
    require(fixture.controller.acceptAiStoryboardCandidates(taskId, candidatesJson),
            fixture.controller.errorMessage());
    auto persistedShots = fixture.controller.shots();
    require(persistedShots.size() == 2, QStringLiteral("逐镜头采纳没有只新增一个已选镜头。"));
    const QVariantMap newShot = persistedShots.last().toMap();
    require(newShot.value(QStringLiteral("title")).toString() == QStringLiteral("候选镜头一")
                && newShot.value(QStringLiteral("workflowStatus")).toString()
                       == QStringLiteral("to_review")
                && newShot.value(QStringLiteral("contentStatus")).toString()
                       == QStringLiteral("suggestion")
                && newShot.value(QStringLiteral("scriptBlockIds")).toStringList()
                       == QStringList{fixture.blockId},
            QStringLiteral("采纳结果没有保留来源或待审核状态。"));
    const QVariantList designCandidates = newShot.value(QStringLiteral("designCandidates")).toList();
    require(designCandidates.size() == 1
                && designCandidates.first().toMap().value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted"),
            QStringLiteral("生成镜头没有保留已采用的设计候选。"));
    require(fixture.controller.aiTask(taskId).value(QStringLiteral("status")).toString()
                == QStringLiteral("accepted"), QStringLiteral("分镜任务状态没有更新为已采纳。"));

    require(fixture.controller.closeProject(), fixture.controller.errorMessage());
    require(fixture.controller.openProject(fixture.projectPath), fixture.controller.errorMessage());
    persistedShots = fixture.controller.shots();
    require(persistedShots.size() == 2
                && persistedShots.last().toMap().value(QStringLiteral("scriptBlockIds")).toStringList()
                       == QStringList{fixture.blockId}
                && persistedShots.last().toMap().value(QStringLiteral("workflowStatus")).toString()
                       == QStringLiteral("to_review"),
            QStringLiteral("分镜来源或审核状态在保存重开后丢失。"));
}

void verifyShotRewriteKeepsCandidateHistory()
{
    Fixture fixture;
    const QVariantMap existing = fixture.controller.shots().first().toMap();
    const QString deviationReason = QStringLiteral("这是主角的梦境，画面有意改用失真的冷绿色调。 ");
    const QVariantMap intentionalDeviation{
        {QStringLiteral("visualToneDeviation"), QStringLiteral("intentional")},
        {QStringLiteral("visualToneDeviationReason"), deviationReason}
    };
    require(fixture.controller.updateShotDesign(
                fixture.controller.currentProjectId(), fixture.episodeId,
                QJsonObject::fromVariantMap(existing).toVariantMap(),
                existing.value(QStringLiteral("description")).toString(), intentionalDeviation),
            fixture.controller.errorMessage());
    require(fixture.controller.updateShot(fixture.existingShotId,
                                         QStringLiteral("原镜头"),
                                         QStringLiteral("原始画面说明。")),
            fixture.controller.errorMessage());
    const QString taskId = prepareTask(fixture, QStringLiteral("shot"), fixture.existingShotId);
    const QString candidate = storyboardCandidate(fixture.sceneId, fixture.existingShotId,
        QStringLiteral("重写后的镜头"), fixture.blockId, true);
    require(fixture.controller.completeAiTask(taskId, candidate, {}), fixture.controller.errorMessage());
    require(fixture.controller.acceptAiStoryboardCandidates(taskId, candidate),
            fixture.controller.errorMessage());
    const QVariantMap rewritten = fixture.controller.shots().first().toMap();
    const QVariantList history = rewritten.value(QStringLiteral("designCandidates")).toList();
    const QVariantMap adoptedDesign = rewritten.value(QStringLiteral("design")).toMap();
    require(rewritten.value(QStringLiteral("title")).toString() == QStringLiteral("重写后的镜头")
                && history.size() == 2
                && history.first().toMap().value(QStringLiteral("status")).toString()
                       == QStringLiteral("candidate")
                && history.last().toMap().value(QStringLiteral("status")).toString()
                       == QStringLiteral("accepted")
                && adoptedDesign.value(QStringLiteral("visualToneDeviation")).toString()
                       == QStringLiteral("intentional")
                && adoptedDesign.value(QStringLiteral("visualToneDeviationReason")).toString()
                       == deviationReason
                && history.last().toMap().value(QStringLiteral("design")).toMap()
                       == adoptedDesign,
            QStringLiteral("单镜头重写没有更新目标、保留候选历史或用户记录的视觉基调偏离。"));
}

void verifyAiRequestRespectsContextSelection()
{
    Fixture fixture;
    MemoryCredentialStore credentials;
    sceneforge::ai::AiSettingsController settings(&credentials);
    sceneforge::ai::AiServiceProfile profile;
    profile.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    profile.name = QStringLiteral("本机分镜测试服务");
    profile.capability = QStringLiteral("text");
    profile.protocol = QStringLiteral("openai_compatible");
    profile.endpoint = QStringLiteral("http://127.0.0.1:31415/v1");
    profile.model = QStringLiteral("test-model");
    profile.dataHandlingNote = QStringLiteral("仅用于本机自动化测试。");
    const QString profileId = settings.upsertProfile(profile.toVariantMap(false));
    require(!profileId.isEmpty(), settings.errorMessage());
    require(settings.saveCredential(profileId, QStringLiteral("test-secret")),
            settings.errorMessage());
    sceneforge::ai::AiGenerationController generation(&fixture.controller, &settings, &credentials);

    const QString excludedTaskId = generation.prepareTask(
        QStringLiteral("storyboard_generate"), QStringLiteral("scene"), fixture.sceneId,
        profileId, false, false, false, QStringLiteral("保持镜头简洁。"));
    require(!excludedTaskId.isEmpty(), generation.errorMessage());
    const QVariantMap excludedTask = fixture.controller.aiTask(excludedTaskId);
    const QString sourceText = QStringLiteral("她停在门口，听见屋内传来脚步声。");
    const QJsonObject excludedManifest = QJsonDocument::fromJson(
        excludedTask.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(!excludedTask.value(QStringLiteral("requestText")).toString().contains(sourceText)
                && excludedManifest.value(QStringLiteral("storyboardSourceBlockIds")).toArray().isEmpty()
                && excludedTask.value(QStringLiteral("systemInstruction")).toString().contains(
                       QStringLiteral("sceneforge.storyboard-candidates.v1")),
            QStringLiteral("分镜请求没有遵循上下文排除选项或结构协议。"));

    const QString includedTaskId = generation.prepareTask(
        QStringLiteral("storyboard_generate"), QStringLiteral("scene"), fixture.sceneId,
        profileId, true, true, true, QStringLiteral("沿用剧本中的动作。"));
    require(!includedTaskId.isEmpty(), generation.errorMessage());
    const QVariantMap includedTask = fixture.controller.aiTask(includedTaskId);
    const QJsonObject includedManifest = QJsonDocument::fromJson(
        includedTask.value(QStringLiteral("contextManifestJson")).toString().toUtf8()).object();
    require(includedTask.value(QStringLiteral("requestText")).toString().contains(sourceText)
                && includedManifest.value(QStringLiteral("storyboardSourceBlockIds")).toArray()
                       .contains(fixture.blockId),
            QStringLiteral("选择包含剧本后，请求预览没有展示准确来源与正文。"));
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("AiStoryboardCandidateTests"));
    try {
        verifyTargetSnapshotsAndStaleProtection();
        verifySelectiveEpisodeAdoptionAndReopen();
        verifyShotRewriteKeepsCandidateHistory();
        verifyAiRequestRespectsContextSelection();
        std::cout << "PASS: storyboard target snapshots, per-shot adoption, stale protection, persistence, and rewrite history\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
