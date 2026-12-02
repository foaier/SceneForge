#include "../src/project/storyboardanalyzer.h"
#include "../src/project/projectcontroller.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool value, const QString& message,
             const std::source_location location = std::source_location::current())
{
    if (!value) throw std::runtime_error(QStringLiteral("测试行 %1：%2").arg(location.line()).arg(message).toStdString());
}
QVariantMap finding(const QVariantMap& report, const QString& code, const QString& scopeId)
{
    for (const auto& value : report.value("findings").toList()) {
        const auto item = value.toMap();
        if (item.value("code") == code && item.value("scopeId") == scopeId) return item;
    }
    return {};
}
QVariantMap firstEpisode(const QVariantMap& report)
{
    return report.value("episodes").toList().first().toMap();
}
ProjectDraft sample()
{
    ProjectDraft draft;
    for (int e = 0; e < 2; ++e) {
        EpisodeDraft episode;
        episode.id = QStringLiteral("episode%1").arg(e);
        episode.title = QStringLiteral("相同集名");
        episode.brief.targetDuration = QStringLiteral("40秒");
        for (int s = 0; s < 3; ++s) {
            SceneDraft scene;
            scene.id = episode.id + QStringLiteral("scene%1").arg(s);
            scene.title = QStringLiteral("相同场名");
            scene.sortOrder = s;
            scene.targetDurationSeconds = 10;
            episode.scenes.append(scene);
        }
        for (int i = 0; i < 3; ++i) {
            ShotDraft shot;
            shot.id = episode.id + QStringLiteral("shot%1").arg(i);
            shot.title = QStringLiteral("相同镜头名");
            shot.sortOrder = i;
            shot.sceneId = episode.scenes[i < 2 ? 0 : 1].id;
            shot.design.durationSeconds = i == 0 ? 3.25 : i == 1 ? 4.5 : 9;
            episode.shots.append(shot);
        }
        ScriptBlockDraft block;
        block.id = episode.id + QStringLiteral("spoken");
        block.blockType = QStringLiteral("dialogue");
        block.sceneId = episode.scenes[1].id;
        block.text = QStringLiteral("关联依据来自本集另一个场次。");
        episode.scriptBlocks.append(block);
        episode.shots[0].scriptBlockIds.append(block.id);
        draft.episodes.append(episode);
    }
    return draft;
}
void verifyScopeIsolation()
{
    auto draft = sample();
    const auto all = StoryboardAnalyzer::analyze(draft, {});
    require(all == StoryboardAnalyzer::analyze(draft, {}, QStringLiteral("project"), {}), QStringLiteral("默认范围不等于全作品"));
    const auto episode = StoryboardAnalyzer::analyze(draft, {}, "episode", "episode0");
    require(episode.value("valid").toBool() && episode.value("episodes").toList().size() == 1
        && firstEpisode(episode).value("id") == "episode0" && firstEpisode(episode) == firstEpisode(all),
        QStringLiteral("单集范围错配同名对象或改变本集汇总"));
    const auto scene = StoryboardAnalyzer::analyze(draft, {}, "scene", "episode0scene0");
    const auto sceneEnvelope = firstEpisode(scene);
    require(!sceneEnvelope.value("summaryAvailable").toBool() && !sceneEnvelope.contains("knownSeconds")
        && sceneEnvelope.value("scenes").toList().size() == 1
        && sceneEnvelope.value("scenes").toList().first() == firstEpisode(all).value("scenes").toList().first(),
        QStringLiteral("场次范围错误使用局部镜头合计比较整集"));
    const auto shot = StoryboardAnalyzer::analyze(draft, {}, "shot", "episode0shot0");
    const auto shotEnvelope = firstEpisode(shot);
    require(!shotEnvelope.value("summaryAvailable").toBool() && !shotEnvelope.contains("knownSeconds")
        && shotEnvelope.value("scenes").toList().isEmpty() && shotEnvelope.value("shots").toList().size() == 1,
        QStringLiteral("单镜头检查生成了局部场次或整集时长比较"));
    const auto sound = finding(shot, "shot_sound_missing", "episode0shot0");
    require(!sound.isEmpty() && sound == finding(all, "shot_sound_missing", "episode0shot0"),
        QStringLiteral("单镜头检查丢失跨场次的明确关联依据"));
    for (const auto& report : {episode, scene, shot}) {
        for (const auto& value : report.value("findings").toList()) {
            const auto item = value.toMap();
            require(item == finding(all, item.value("code").toString(), item.value("scopeId").toString()),
                QStringLiteral("局部检查改变了提示身份或依据"));
            require(item.value("scopeId").toString().startsWith(QStringLiteral("episode0")),
                QStringLiteral("局部检查越界到同名的另一集"));
            if (report == shot) require(item.value("shotId") == "episode0shot0", QStringLiteral("单镜头混入其他结果"));
            if (report == scene) require(item.value("scopeId") == "episode0scene0"
                || item.value("shotId") == "episode0shot0" || item.value("shotId") == "episode0shot1",
                QStringLiteral("单场检查混入其他场次或本集结果"));
        }
    }
    const auto emptyScene = StoryboardAnalyzer::analyze(draft, {}, "scene", "episode0scene2");
    require(emptyScene.value("findings").toList().size() == 1
        && !finding(emptyScene, "scene_shots_missing", "episode0scene2").isEmpty(), QStringLiteral("空场次范围不正确"));
    const QVariantMap statuses{{sound.value("id").toString(), QStringLiteral("ignored")}};
    for (const auto& scope : {QStringLiteral("project"), QStringLiteral("episode"), QStringLiteral("scene"), QStringLiteral("shot")}) {
        const auto id = scope == "project" ? QString() : scope == "episode" ? QStringLiteral("episode0")
            : scope == "scene" ? QStringLiteral("episode0scene0") : QStringLiteral("episode0shot0");
        require(finding(StoryboardAnalyzer::analyze(draft, statuses, scope, id), "shot_sound_missing", "episode0shot0").value("status") == "ignored",
            QStringLiteral("不同检查范围未共享同一依据的复核状态"));
    }
    draft.episodes[0].scriptBlocks[0].text = QStringLiteral("依据已改变");
    require(finding(StoryboardAnalyzer::analyze(draft, statuses, "shot", "episode0shot0"), "shot_sound_missing", "episode0shot0")
        .value("status").toString().isEmpty(), QStringLiteral("范围外关联依据变化仍沿用旧忽略"));
}
void verifyInvalidScopes()
{
    auto draft = sample();
    for (const auto& request : QList<QPair<QString, QString>>{{"scene", ""}, {"shot", "missing"},
        {"episode", "episode0shot0"}, {"unknown", "episode0"}, {"project", "episode0"}, {"", ""}}) {
        const auto report = StoryboardAnalyzer::analyze(draft, {}, request.first, request.second);
        require(!report.value("valid").toBool() && !report.value("error").toString().isEmpty()
            && !report.contains("findings"), QStringLiteral("无效范围退化为全作品或空的通过结果"));
    }
    draft.episodes[0].shots[0].sceneId.clear();
    const auto missing = StoryboardAnalyzer::analyze(draft, {}, "shot", "episode0shot0");
    require(!finding(missing, "shot_scene_missing", "episode0shot0").isEmpty(), QStringLiteral("单镜头丢失无效关联的防御检查"));
    draft.episodes[0].title.clear();
    require(StoryboardAnalyzer::analyze(draft, {}, "episode", "episode0").value("valid").toBool(), QStringLiteral("按名称而非身份验证范围"));
    draft.episodes[0].shots.clear();
    require(!StoryboardAnalyzer::analyze(draft, {}, "shot", "episode0shot0").value("valid").toBool(), QStringLiteral("已删除目标仍可检查"));
    require(StoryboardAnalyzer::analyze(ProjectDraft{}, {}).value("episodes").toList().isEmpty(), QStringLiteral("空作品范围不正确"));
}
void save(ProjectController& controller)
{
    controller.retrySave();
    QElapsedTimer timer;
    timer.start();
    while (controller.saveStatus() != QStringLiteral("saved") && timer.elapsed() < 5000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(controller.saveStatus() == QStringLiteral("saved"), controller.errorMessage());
}
void verifyControllerWorkflow()
{
    QTemporaryDir directory;
    ProjectController controller;
    require(controller.setLibraryRoot(directory.path()) && controller.createProject(QStringLiteral("局部检查"), {}, QStringLiteral("series"))
        && controller.createScene(), controller.errorMessage());
    const auto projectId = controller.currentProjectId();
    const auto episodeId = controller.currentEpisodeId();
    const auto sceneId = controller.scenes().first().toMap().value("id").toString();
    require(controller.createShot(sceneId) && controller.createShot(sceneId), controller.errorMessage());
    const auto shotId = controller.shots().first().toMap().value("id").toString();
    const auto otherShotId = controller.shots().last().toMap().value("id").toString();
    const auto before = controller.shots();
    controller.runQualityCheck();
    const auto outsideId = finding(controller.qualityReport(), "shot_subject_missing", otherShotId).value("id").toString();
    require(controller.runStoryboardCheck(projectId, "shot", shotId), controller.errorMessage());
    const auto id = finding(controller.qualityReport(), "shot_subject_missing", shotId).value("id").toString();
    require(controller.qualityReport().value("kind") == "storyboard" && !controller.qualityReport().contains("projectEstimate")
        && !controller.setQualityFindingStatus(outsideId, "ignored"), QStringLiteral("局部报告混入全文估算或允许处理范围外提示"));
    require(controller.createEpisode(QStringLiteral("另一个集")), controller.errorMessage());
    const auto otherEpisode = controller.currentEpisodeId();
    require(controller.runStoryboardCheck(projectId, "shot", shotId) && controller.setQualityFindingStatus(id, "ignored"), controller.errorMessage());
    require(controller.currentEpisodeId() == otherEpisode && controller.qualityReport().value("scope").toMap().value("targetId") == shotId,
        QStringLiteral("处理提示时跟随当前集错换检查对象"));
    require(controller.runStoryboardCheck(projectId, "scene", sceneId)
        && finding(controller.qualityReport(), "shot_subject_missing", shotId).value("status") == "ignored", controller.errorMessage());
    require(controller.selectEpisode(episodeId) && controller.shots() == before, QStringLiteral("检查或处理提示改变镜头内容"));
    const auto path = controller.currentProjectPath();
    save(controller);
    require(controller.closeProject() && controller.openProject(path)
        && controller.runStoryboardCheck(projectId, "episode", episodeId), controller.errorMessage());
    require(finding(controller.qualityReport(), "shot_subject_missing", shotId).value("status") == "ignored", QStringLiteral("局部复核状态重开丢失"));
    controller.runQualityCheck();
    require(controller.qualityReport().value("kind") == "combined"
        && finding(controller.qualityReport(), "shot_subject_missing", shotId).value("status") == "ignored", QStringLiteral("综合检查没有复用局部复核状态"));
    require(!controller.runStoryboardCheck(QStringLiteral("other-project"), "shot", shotId) && controller.qualityReport().isEmpty(),
        QStringLiteral("过期作品请求仍显示旧报告"));
    require(controller.runStoryboardCheck(projectId, "shot", shotId) && controller.removeShot(shotId)
        && controller.qualityReport().isEmpty() && !controller.runStoryboardCheck(projectId, "shot", shotId),
        QStringLiteral("删除目标后仍生成检查结果"));
    require(!controller.setQualityFindingStatus(id, "addressed"), QStringLiteral("已失效目标仍能处理提示"));
    save(controller);
    require(controller.closeProject() && !controller.runStoryboardCheck(projectId, "project", {}), QStringLiteral("无作品仍可检查"));
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("StoryboardScopeTests"));
    try {
        verifyScopeIsolation();
        verifyInvalidScopes();
        verifyControllerWorkflow();
        std::cout << "Storyboard scope checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
