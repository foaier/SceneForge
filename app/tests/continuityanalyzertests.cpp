#include "../src/project/storyboardanalyzer.h"
#include "../src/project/projectcontroller.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QTemporaryDir>
#include <QTimer>
#include <QVariantMap>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;

namespace {

void require(bool condition, const QString& message,
             const std::source_location location = std::source_location::current())
{
    if (!condition) {
        throw std::runtime_error(QStringLiteral("测试行 %1：%2")
            .arg(location.line()).arg(message).toStdString());
    }
}

QVariantMap finding(const QVariantMap& report, const QString& code)
{
    for (const QVariant& value : report.value(QStringLiteral("findings")).toList()) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("code")).toString() == code) return item;
    }
    return {};
}

ProjectDraft sample()
{
    ProjectDraft project;
    EpisodeDraft episode;
    episode.id = QStringLiteral("episode-1");
    episode.title = QStringLiteral("第一集");

    const auto bible = [](const QString& id, const QString& type, const QString& name) {
        BibleItemDraft item;
        item.id = id;
        item.itemType = type;
        item.name = name;
        return item;
    };
    const BibleItemDraft character = bible(QStringLiteral("character-1"), QStringLiteral("character"), QStringLiteral("林岚"));
    const BibleItemDraft location = bible(QStringLiteral("location-1"), QStringLiteral("location"), QStringLiteral("古宅"));
    const BibleItemDraft prop = bible(QStringLiteral("prop-1"), QStringLiteral("prop"), QStringLiteral("盒子"));
    const BibleItemDraft relationship = bible(QStringLiteral("relationship-1"), QStringLiteral("relationship"), QStringLiteral("林岚与周航"));
    BibleItemDraft tone = bible(QStringLiteral("tone-1"), QStringLiteral("visual_tone"), QStringLiteral("二维风格"));
    tone.details.insert(QStringLiteral("style"), QStringLiteral("二维动画"));
    project.bibleItems = {character, location, prop, relationship, tone};
    episode.bibleItemIds = {tone.id};

    SceneDraft scene;
    scene.id = QStringLiteral("scene-1");
    scene.sortOrder = 0;
    scene.title = QStringLiteral("古宅正厅");
    scene.breakdown.characters = QStringLiteral("林岚、未登记角色");
    scene.breakdown.location = QStringLiteral("古宅、未登记地点");
    scene.breakdown.props = QStringLiteral("盒子、神秘令牌");
    scene.breakdown.timeOfDay = QStringLiteral("白天");
    scene.breakdown.setting = QStringLiteral("晴天");
    scene.bibleItemIds = {character.id, location.id, prop.id};
    episode.scenes.append(scene);

    ShotDraft first;
    first.id = QStringLiteral("shot-1");
    first.sceneId = scene.id;
    first.sortOrder = 0;
    first.title = QStringLiteral("第一镜头");
    first.description = QStringLiteral("林岚长发，室内，打开盒子，红色外套，信任同伴，白天晴天，二维动画。");
    first.design.subject = QStringLiteral("林岚");
    first.design.action = QStringLiteral("打开盒子");
    first.bibleItemIds = {character.id, location.id, prop.id, relationship.id, tone.id};

    ShotDraft second = first;
    second.id = QStringLiteral("shot-2");
    second.sortOrder = 1;
    second.title = QStringLiteral("第二镜头");
    second.description = QStringLiteral("林岚短发，室外，关闭盒子，蓝色外套，怀疑同伴，夜晚雨天，实拍。");
    second.design.action = QStringLiteral("关闭盒子");
    episode.shots = {first, second};
    project.episodes.append(episode);
    return project;
}

void verifyEightContinuityDimensionsAndUndefinedReferences()
{
    const ProjectDraft project = sample();
    const QVariantMap report = StoryboardAnalyzer::analyze(project, {});
    const QStringList expected{
        QStringLiteral("continuity_character_conflict"),
        QStringLiteral("continuity_location_conflict"),
        QStringLiteral("continuity_prop_conflict"),
        QStringLiteral("continuity_costume_conflict"),
        QStringLiteral("continuity_time_conflict"),
        QStringLiteral("continuity_environment_conflict"),
        QStringLiteral("continuity_relationship_conflict"),
        QStringLiteral("continuity_visual_style_conflict"),
        QStringLiteral("continuity_character_unregistered"),
        QStringLiteral("continuity_prop_unregistered"),
        QStringLiteral("continuity_event_source_unknown")
    };
    for (const QString& code : expected) {
        const QVariantMap item = finding(report, code);
        require(!item.isEmpty(), QStringLiteral("缺少连续性提示：") + code);
        require(item.value(QStringLiteral("category")).toString() == QStringLiteral("storyboard"),
                QStringLiteral("连续性提示没有进入人工复核流程：") + code);
    }
    const QVariantMap conflict = finding(report, QStringLiteral("continuity_character_conflict"));
    require(conflict.value(QStringLiteral("shotId")).toString() == QStringLiteral("shot-2")
        && conflict.value(QStringLiteral("relatedShotId")).toString() == QStringLiteral("shot-1")
        && conflict.value(QStringLiteral("reason")).toString().contains(QStringLiteral("长发"))
        && conflict.value(QStringLiteral("reason")).toString().contains(QStringLiteral("短发")),
        QStringLiteral("冲突没有包含双方镜头身份和可核对的文字依据。"));
    require(!finding(report, QStringLiteral("continuity_location_unregistered")).isEmpty(),
            QStringLiteral("没有提示未登记地点。"));
    require(report.value(QStringLiteral("basis")).toString().contains(QStringLiteral("图片实际画面")),
            QStringLiteral("报告没有说明连续性分析的能力边界。"));
    require(project.episodes.first().shots.first().description.contains(QStringLiteral("长发"))
        && project.episodes.first().shots.last().description.contains(QStringLiteral("短发")),
        QStringLiteral("只读连续性分析改动了镜头正文。"));

    ProjectDraft eventProject = project;
    ScriptBlockDraft actionSource;
    actionSource.id = QStringLiteral("action-source");
    actionSource.sceneId = QStringLiteral("scene-1");
    actionSource.blockType = QStringLiteral("action");
    actionSource.text = QStringLiteral("林岚打开盒子。");
    eventProject.episodes[0].scriptBlocks.append(actionSource);
    eventProject.episodes[0].shots[1].scriptBlockIds = {actionSource.id};
    const QVariantMap eventReport = StoryboardAnalyzer::analyze(eventProject, {});
    const QVariantMap eventConflict = finding(eventReport, QStringLiteral("continuity_event_conflict"));
    require(!eventConflict.isEmpty()
        && eventConflict.value(QStringLiteral("reason")).toString().contains(QStringLiteral("打开"))
        && eventConflict.value(QStringLiteral("reason")).toString().contains(QStringLiteral("关闭")),
        QStringLiteral("没有根据关联剧本和镜头动作提示可能的事件方向冲突。"));

    ProjectDraft unanchoredEventProject = project;
    actionSource.text = QStringLiteral("林岚走进古宅。");
    unanchoredEventProject.episodes[0].scriptBlocks.append(actionSource);
    unanchoredEventProject.episodes[0].shots[1].scriptBlockIds = {actionSource.id};
    unanchoredEventProject.episodes[0].shots[1].design.action = QStringLiteral("林岚打开盒子");
    const QVariantMap unanchoredEventReport = StoryboardAnalyzer::analyze(
        unanchoredEventProject, {});
    const QVariantMap unanchoredEvent = finding(
        unanchoredEventReport, QStringLiteral("continuity_event_unanchored"));
    require(!unanchoredEvent.isEmpty()
        && unanchoredEvent.value(QStringLiteral("reason")).toString().contains(QStringLiteral("打开"))
        && unanchoredEvent.value(QStringLiteral("reason")).toString().contains(QStringLiteral("走进")),
        QStringLiteral("没有提示镜头动作包含剧本未明确提及的已识别事件词。"));

    ProjectDraft anchoredSynonymProject = unanchoredEventProject;
    anchoredSynonymProject.episodes[0].scriptBlocks.last().text = QStringLiteral("林岚打开盒子。");
    anchoredSynonymProject.episodes[0].shots[1].design.action = QStringLiteral("林岚推开盒子");
    const QVariantMap anchoredSynonymReport = StoryboardAnalyzer::analyze(
        anchoredSynonymProject, {});
    require(finding(anchoredSynonymReport,
                    QStringLiteral("continuity_event_unanchored")).isEmpty(),
            QStringLiteral("剧本已有同一动作类别的近义词时仍提示事件未锚定。"));

    ProjectDraft entityProject = project;
    BibleItemDraft unlinkedCharacter;
    unlinkedCharacter.id = QStringLiteral("character-unlinked");
    unlinkedCharacter.itemType = QStringLiteral("character");
    unlinkedCharacter.name = QStringLiteral("周远");
    entityProject.bibleItems.append(unlinkedCharacter);
    BibleItemDraft unlinkedProp;
    unlinkedProp.id = QStringLiteral("prop-unlinked");
    unlinkedProp.itemType = QStringLiteral("prop");
    unlinkedProp.name = QStringLiteral("铜钥匙");
    entityProject.bibleItems.append(unlinkedProp);
    entityProject.episodes[0].shots[1].design.subject = QStringLiteral("周远");
    entityProject.episodes[0].shots[1].description = QStringLiteral("周远拿起铜钥匙。");
    const QVariantMap entityReport = StoryboardAnalyzer::analyze(entityProject, {});
    const QVariantMap characterReference = finding(
        entityReport, QStringLiteral("continuity_character_reference_missing"));
    const QVariantMap propReference = finding(
        entityReport, QStringLiteral("continuity_prop_reference_missing"));
    require(!characterReference.isEmpty()
        && characterReference.value(QStringLiteral("shotId")).toString() == QStringLiteral("shot-2"),
        QStringLiteral("镜头主体提及已登记但未关联的角色时没有提示。"));
    require(!propReference.isEmpty()
        && propReference.value(QStringLiteral("shotId")).toString() == QStringLiteral("shot-2"),
        QStringLiteral("镜头画面提及已登记但未关联的道具时没有提示。"));

    entityProject.episodes[0].shots[1].design.subject = QStringLiteral("神秘访客");
    const QVariantMap unknownSubjectReport = StoryboardAnalyzer::analyze(entityProject, {});
    const QVariantMap unknownSubject = finding(
        unknownSubjectReport, QStringLiteral("continuity_subject_unregistered"));
    require(!unknownSubject.isEmpty()
        && unknownSubject.value(QStringLiteral("shotId")).toString() == QStringLiteral("shot-2"),
        QStringLiteral("镜头主体中的未知名称没有生成待人工核对提示。"));

    entityProject.episodes[0].shots[1].bibleItemIds.append(unlinkedCharacter.id);
    const QVariantMap linkedSubjectReport = StoryboardAnalyzer::analyze(entityProject, {});
    require(finding(linkedSubjectReport,
                    QStringLiteral("continuity_character_reference_missing")).isEmpty(),
            QStringLiteral("镜头已关联其角色设定仍提示缺少关联。"));
}

void verifyScopeAndReviewIdentity()
{
    const ProjectDraft project = sample();
    const QVariantMap episodeReport = StoryboardAnalyzer::analyze(
        project, {}, QStringLiteral("episode"), QStringLiteral("episode-1"));
    const QVariantMap sceneReport = StoryboardAnalyzer::analyze(
        project, {}, QStringLiteral("scene"), QStringLiteral("scene-1"));
    require(!finding(episodeReport, QStringLiteral("continuity_character_conflict")).isEmpty()
        && !finding(sceneReport, QStringLiteral("continuity_character_conflict")).isEmpty(),
        QStringLiteral("剧集或场次范围没有运行连续性冲突检查。"));
    const QVariantMap localReport = StoryboardAnalyzer::analyze(
        project, {}, QStringLiteral("shot"), QStringLiteral("shot-2"));
    const QVariantMap conflict = finding(localReport, QStringLiteral("continuity_character_conflict"));
    require(!conflict.isEmpty()
        && conflict.value(QStringLiteral("relatedShotId")).toString() == QStringLiteral("shot-1"),
        QStringLiteral("单镜头复查没有使用前后相邻镜头作为比较依据。"));
    require(finding(localReport, QStringLiteral("continuity_event_source_unknown"))
                .value(QStringLiteral("shotId")).toString() == QStringLiteral("shot-2"),
            QStringLiteral("单镜头复查越界或遗漏目标镜头。"));

    QVariantMap reviewedStatuses;
    reviewedStatuses.insert(conflict.value(QStringLiteral("id")).toString(), QVariantMap{
        {QStringLiteral("status"), QStringLiteral("intentional")},
        {QStringLiteral("reviewReason"), QStringLiteral("角色在此处经历了明确的外观变化。")}
    });
    const QVariantMap reviewedReport = StoryboardAnalyzer::analyze(
        project, reviewedStatuses, QStringLiteral("shot"), QStringLiteral("shot-2"));
    const QVariantMap reviewed = finding(reviewedReport, QStringLiteral("continuity_character_conflict"));
    require(reviewed.value(QStringLiteral("id")) == conflict.value(QStringLiteral("id"))
        && reviewed.value(QStringLiteral("status")).toString() == QStringLiteral("intentional")
        && reviewed.value(QStringLiteral("reviewReason")).toString()
               == QStringLiteral("角色在此处经历了明确的外观变化。"),
        QStringLiteral("相同依据不能保留人工有意变化理由。"));

    ProjectDraft changed = project;
    changed.episodes[0].shots[1].description += QStringLiteral("人物已戴上面具。");
    const QVariantMap changedReport = StoryboardAnalyzer::analyze(
        changed, reviewedStatuses, QStringLiteral("shot"), QStringLiteral("shot-2"));
    require(finding(changedReport, QStringLiteral("continuity_character_conflict"))
                .value(QStringLiteral("status")).toString().isEmpty(),
            QStringLiteral("证据改变后错误继承了旧复核状态。"));
}

void verifyControllerReviewAndPersistence()
{
    QTemporaryDir directory;
    require(directory.isValid(), QStringLiteral("无法创建连续性复核测试目录。"));
    ProjectController controller;
    require(controller.setLibraryRoot(directory.path())
        && controller.createProject(QStringLiteral("连续性复核"), {})
        && controller.createScene(), controller.errorMessage());
    const QString episodeId = controller.currentEpisodeId();
    const QString sceneId = controller.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createBibleItem(QStringLiteral("character"), QStringLiteral("林岚"),
                                       QStringLiteral("主角")), controller.errorMessage());
    const QString characterId = controller.bibleItems().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId) && controller.createShot(sceneId), controller.errorMessage());
    const QString firstShotId = controller.shots().at(0).toMap().value(QStringLiteral("id")).toString();
    const QString secondShotId = controller.shots().at(1).toMap().value(QStringLiteral("id")).toString();
    require(controller.setShotBibleReference(firstShotId, characterId, true)
        && controller.setShotBibleReference(secondShotId, characterId, true)
        && controller.updateShot(firstShotId, QStringLiteral("第一镜头"), QStringLiteral("林岚长发。"))
        && controller.updateShot(secondShotId, QStringLiteral("第二镜头"), QStringLiteral("林岚短发。")),
        controller.errorMessage());
    const QString projectPath = controller.currentProjectPath();
    const QString projectId = controller.currentProjectId();
    const QVariantList originalShots = controller.shots();
    require(controller.runStoryboardCheck(projectId, QStringLiteral("episode"), episodeId),
            controller.errorMessage());
    QVariantMap characterConflict;
    for (const QVariant& value : controller.qualityReport().value(QStringLiteral("findings")).toList()) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("code")) == QStringLiteral("continuity_character_conflict")) {
            characterConflict = item;
            break;
        }
    }
    require(!characterConflict.isEmpty(), QStringLiteral("控制器没有显示角色连续性提示。"));
    const QString reason = QStringLiteral("此处是主角完成伪装后的外观变化。 ");
    require(controller.setQualityFindingIntentional(projectId, characterConflict, reason)
        && controller.shots() == originalShots,
        QStringLiteral("有意变化记录没有保存，或检查修改了镜头。") + controller.errorMessage());
    const auto refreshed = controller.qualityReport().value(QStringLiteral("findings")).toList();
    bool reviewed = false;
    for (const QVariant& value : refreshed) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("code")) == QStringLiteral("continuity_character_conflict")) {
            reviewed = item.value(QStringLiteral("status")) == QStringLiteral("intentional")
                && item.value(QStringLiteral("reviewReason")) == reason.trimmed();
        }
    }
    require(reviewed, QStringLiteral("界面复核后没有显示记录理由。"));

    controller.retrySave();
    QElapsedTimer timer;
    timer.start();
    while (controller.saveStatus() != QStringLiteral("saved") && timer.elapsed() < 5000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(controller.saveStatus() == QStringLiteral("saved"), controller.errorMessage());
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    require(controller.runStoryboardCheck(projectId, QStringLiteral("episode"), episodeId),
            controller.errorMessage());
    reviewed = false;
    for (const QVariant& value : controller.qualityReport().value(QStringLiteral("findings")).toList()) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("code")) == QStringLiteral("continuity_character_conflict")) {
            reviewed = item.value(QStringLiteral("status")) == QStringLiteral("intentional")
                && item.value(QStringLiteral("reviewReason")) == reason.trimmed();
        }
    }
    require(reviewed, QStringLiteral("保存重开丢失了连续性提示的人工理由。"));
    require(controller.closeProject(), controller.errorMessage());
}

void verifySceneVisualToneExceptionScope()
{
    ProjectDraft project = sample();
    auto& episode = project.episodes[0];
    SceneDraft secondScene = episode.scenes.first();
    secondScene.id = QStringLiteral("scene-2");
    secondScene.sortOrder = 1;
    episode.scenes.append(secondScene);
    episode.shots[1].sceneId = secondScene.id;
    require(!finding(StoryboardAnalyzer::analyze(project, {}),
                     QStringLiteral("continuity_visual_style_conflict")).isEmpty(),
            QStringLiteral("未声明例外的跨场风格变化缺少提示。"));
    episode.scenes[1].breakdown.visualToneException = QStringLiteral("回忆结束后有意切换为实拍风格。");
    const QVariantMap crossScene = StoryboardAnalyzer::analyze(project, {});
    require(finding(crossScene, QStringLiteral("continuity_visual_style_conflict")).isEmpty()
                && !finding(crossScene, QStringLiteral("continuity_costume_conflict")).isEmpty(),
            QStringLiteral("场次视觉例外未允许跨场风格转换，或错误屏蔽了服装差异。"));
    episode.shots[0].sceneId = secondScene.id;
    require(!finding(StoryboardAnalyzer::analyze(project, {}),
                     QStringLiteral("continuity_visual_style_conflict")).isEmpty(),
            QStringLiteral("场次例外错误屏蔽了同场镜头间的风格冲突。"));
}

} // namespace

int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ContinuityAnalyzerTests"));
    try {
        verifyEightContinuityDimensionsAndUndefinedReferences();
        verifyScopeAndReviewIdentity();
        verifySceneVisualToneExceptionScope();
        verifyControllerReviewAndPersistence();
        std::cout << "Continuity dimensions, undefined references, scoped checks and review identity passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << "FAIL: " << error.what() << '\n';
        return 1;
    }
}
