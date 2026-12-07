#include "../src/project/projectcontroller.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QSettings>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <iostream>
#include <source_location>
#include <stdexcept>

using sceneforge::project::ProjectController;
namespace {
void require(bool result, const QString& message,
    const std::source_location location = std::source_location::current())
{
    if (!result) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString());
}
void save(ProjectController& c)
{
    c.retrySave();
    QEventLoop loop;
    QObject::connect(&c, &ProjectController::saveStatusChanged, &loop, [&] {
        if (c.saveStatus() == "saved" || c.saveStatus() == "failed") loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    require(c.saveStatus() == "saved", c.errorMessage());
}
QString id(const QVariantList& list, qsizetype index = 0) { return list[index].toMap().value("id").toString(); }
bool apply(ProjectController& c, const QString& action, const QString& target = {}, const QString& boundary = {})
{
    return c.applyStoryStructure(c.storyStructureSnapshot(), action, target, boundary);
}
void verifyStructure()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject(QStringLiteral("拆分合并"), {}, "series") && c.createScene(), c.errorMessage());
    const auto project = c.currentProjectPath();
    const auto episode = c.currentEpisodeId();
    const auto scene = id(c.scenes());
    const auto first = id(c.scriptBlocks());
    require(c.setScriptBlockScene(first, scene) && c.updateScriptBlock(first, "action", QStringLiteral("甲乙丙丁"))
        && c.createShot(scene), c.errorMessage());
    const auto shot = id(c.shots());
    require(c.setShotScriptBlock(shot, first, true) && c.splitScriptBlock(first, 2), c.errorMessage());
    const auto second = id(c.scriptBlocks(), 1);
    require(c.shots()[0].toMap().value("scriptBlockIds").toStringList() == QStringList{first, second}, QStringLiteral("拆分引用未完整保留"));
    save(c);
    require(c.mergeScriptBlocks(first, second), c.errorMessage());
    save(c);
    require(c.shots()[0].toMap().value("scriptBlockIds").toStringList() == QStringList{first}, QStringLiteral("合并引用未迁移去重"));
    require(c.updateScriptBlock(first, "action", QString::fromUtf8("甲😀乙")), c.errorMessage());
    require(!c.splitScriptBlock(first, 2), QStringLiteral("拆坏 Unicode 字符"));
    require(c.splitScriptBlock(first, 3), c.errorMessage());
    const auto splitBlock = id(c.scriptBlocks(), 1);
    require(c.setShotScriptBlock(shot, first, false) && c.createVisualReference(scene), c.errorMessage());
    const auto reference = id(c.visualReferences());
    require(c.setVisualReferenceShot(reference, shot, true), c.errorMessage());
    save(c);
    const auto baseline = c.storyStructureSnapshot();
    require(!c.previewStoryStructure(baseline, "split_scene", scene, splitBlock).isEmpty(), c.errorMessage());
    require(c.updateSceneTitle(scene, QStringLiteral("旧钟楼")), c.errorMessage());
    require(!c.applyStoryStructure(baseline, "split_scene", scene, splitBlock), QStringLiteral("旧窗口仍被应用"));
    const QString firstException = QStringLiteral("开场采用黑白二维线稿。");
    require(c.updateSceneBreakdown(c.sceneDetailsSnapshot(scene), {
                {QStringLiteral("visualToneException"), firstException}}), c.errorMessage());
    require(apply(c, "split_scene", scene, splitBlock), c.errorMessage());
    const auto newScene = id(c.scenes(), 1);
    require(c.sceneDetailsSnapshot(newScene).value(QStringLiteral("scene")).toMap()
                .value(QStringLiteral("breakdown")).toMap().value(QStringLiteral("visualToneException"))
                    == firstException, QStringLiteral("拆分场次丢失了视觉基调例外。"));
    const QString secondException = QStringLiteral("结尾恢复彩色三维画面。");
    require(c.updateSceneBreakdown(c.sceneDetailsSnapshot(newScene), {
                {QStringLiteral("visualToneException"), secondException}}), c.errorMessage());
    save(c);
    require(c.scenes().size() == 2 && c.scriptBlocks()[1].toMap().value("sceneId") == newScene
        && c.shots()[0].toMap().value("sceneId") == newScene
        && c.visualReferences()[0].toMap().value("sceneId") == newScene, QStringLiteral("新场次或下游归属不正确"));
    const auto savedBlocks = c.scriptBlocks();
    require(c.closeProject() && c.openProject(project), c.errorMessage());
    require(c.scriptBlocks() == savedBlocks, QStringLiteral("场次拆分重开丢失"));
    require(c.createScriptVersion(QStringLiteral("中文"), "original"), c.errorMessage());
    save(c);
    require(apply(c, "split_episode", episode, newScene), c.errorMessage());
    require(c.episodes().size() == 2 && c.scenes().size() == 1 && c.shots().isEmpty(), QStringLiteral("剧集拆分错误"));
    const auto secondEpisode = id(c.episodes(), 1);
    require(c.selectEpisode(secondEpisode) && id(c.scenes()) == newScene && id(c.shots()) == shot
        && id(c.visualReferences()) == reference && id(c.scriptBlocks()) == splitBlock, QStringLiteral("移动身份丢失"));
    require(c.closeProject() && c.openProject(project) && c.selectEpisode(episode), c.errorMessage());
    require(apply(c, "merge_episode", episode), c.errorMessage());
    require(c.episodes().size() == 1 && c.scenes().size() == 2 && c.scriptBlocks().size() == 2
        && c.scriptVersions().size() == 1, QStringLiteral("合集丢失版本或内容"));
    require(apply(c, "merge_scene", scene), c.errorMessage());
    require(c.scenes().size() == 1 && c.scriptBlocks()[1].toMap().value("sceneId") == scene
        && c.shots()[0].toMap().value("sceneId") == scene, QStringLiteral("场次合并关联错误"));
    require(c.closeProject() && c.openProject(project), c.errorMessage());
    require(c.scenes().size() == 1 && c.scriptBlocks().size() == 2 && c.visualReferences().size() == 1, QStringLiteral("重开合并不完整"));
    const QString mergedException = c.sceneDetailsSnapshot(scene).value(QStringLiteral("scene")).toMap()
        .value(QStringLiteral("breakdown")).toMap().value(QStringLiteral("visualToneException")).toString();
    require(mergedException.contains(firstException) && mergedException.contains(secondException),
            QStringLiteral("场次合并或重开丢失了视觉例外说明。"));
    require(!apply(c, "merge_episode", episode) && !apply(c, "merge_scene", scene), QStringLiteral("尾项允许合并"));
    require(c.closeProject(), c.errorMessage());
}
void verifyFailure()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject("Failure", {}, "series") && c.createScene() && c.createScene(), c.errorMessage());
    auto scenes = c.scenes();
    const auto first = id(scenes), second = id(scenes, 1);
    const auto block = id(c.scriptBlocks());
    require(c.setScriptBlockScene(block, first) && c.createShot(second), c.errorMessage());
    const auto shot = id(c.shots());
    require(c.setShotScriptBlock(shot, block, true), c.errorMessage());
    save(c);
    const auto before = c.storyStructureSnapshot();
    require(!apply(c, "split_episode", c.currentEpisodeId(), second), QStringLiteral("跨集引用被静默删除"));
    require(c.storyStructureSnapshot() == before, QStringLiteral("失败改变了草稿"));
    require(c.updateSceneBreakdown(c.sceneDetailsSnapshot(first), {
                {QStringLiteral("visualToneException"), QString(2000, QChar(0x753B))}})
                && c.updateSceneBreakdown(c.sceneDetailsSnapshot(second), {
                    {QStringLiteral("visualToneException"), QString(2000, QChar(0x8272))}}), c.errorMessage());
    save(c);
    const auto beforeOversizedMerge = c.storyStructureSnapshot();
    require(c.previewStoryStructure(beforeOversizedMerge, "merge_scene", first, {}).isEmpty()
                && !apply(c, "merge_scene", first)
                && c.errorMessage().contains(QStringLiteral("4000"))
                && c.storyStructureSnapshot() == beforeOversizedMerge,
            QStringLiteral("场次合并的例外说明超长时没有完整保留原场次。"));
    require(c.setShotScriptBlock(shot, block, false), c.errorMessage());
    save(c);
    auto db = QSqlDatabase::addDatabase("QSQLITE", "structure-failure");
    db.setDatabaseName(QDir(c.currentProjectPath()).filePath("project.sqlite"));
    require(db.open(), "db");
    QSqlQuery q(db);
    require(q.exec("CREATE TRIGGER reject_structure BEFORE INSERT ON episodes BEGIN SELECT RAISE(ABORT, 'injected'); END"), "trigger");
    const auto state = c.storyStructureSnapshot();
    require(!apply(c, "split_episode", c.currentEpisodeId(), second), QStringLiteral("写入失败未返回"));
    require(c.storyStructureSnapshot() == state, QStringLiteral("写入失败改变内存"));
    require(q.exec("DROP TRIGGER reject_structure"), "drop");
    require(apply(c, "split_episode", c.currentEpisodeId(), second), c.errorMessage());
    require(c.selectEpisode(id(c.episodes(), 1)), c.errorMessage());
    const auto emptyBlock = id(c.scriptBlocks());
    const auto path = c.currentProjectPath();
    const auto splitEpisode = c.currentEpisodeId();
    require(c.closeProject() && c.openProject(path) && c.selectEpisode(splitEpisode)
        && id(c.scriptBlocks()) == emptyBlock, QStringLiteral("空集拆分的段落身份重开变化"));
    require(c.closeProject(), c.errorMessage());
    db.close();
}
void verifyShotsAndImpactLocations()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject("Shot changes", {}, "series") && c.createScene(), c.errorMessage());
    const auto firstScene = id(c.scenes());
    require(c.createScene(), c.errorMessage());
    const auto scene = id(c.scenes(), 1);
    const auto episode = c.currentEpisodeId();
    const auto block = id(c.scriptBlocks());
    require(c.setScriptBlockScene(block, scene) && c.createShot(scene), c.errorMessage());
    const auto shot = id(c.shots());
    require(c.setShotScriptBlock(shot, block, true) && c.createVisualReference(scene), c.errorMessage());
    const auto ref = id(c.visualReferences());
    require(c.setVisualReferenceShot(ref, shot, true), c.errorMessage());
    const auto firstMediaPath = temp.filePath(QStringLiteral("first.mp4"));
    QFile firstMedia(firstMediaPath);
    require(firstMedia.open(QIODevice::WriteOnly) && firstMedia.write("first") == 5,
            QStringLiteral("无法创建第一个媒体测试文件"));
    firstMedia.close();
    require(c.importShotMediaAsset(shot, QStringLiteral("video"), QUrl::fromLocalFile(firstMediaPath),
                                   QStringLiteral("picture")), c.errorMessage());
    require(c.updateShotDesign(c.currentProjectId(), episode, c.shots()[0].toMap(), "",
        {{"durationSeconds", 12.5}, {"subject", "Alice"}}), c.errorMessage());
    save(c);
    bool shotMediaReviewFound = false;
    for (const QVariant& value : c.storyImpacts()) {
        const QVariantMap impact = value.toMap();
        if (impact.value("targetType") == "shot" && impact.value("shotId") == shot
            && impact.value("evidence").toString().contains(QStringLiteral("first.mp4"))) {
            shotMediaReviewFound = true;
        }
    }
    require(shotMediaReviewFound, QStringLiteral("镜头变化未提示关联视频素材待复核"));
    const QVariantMap sceneBaseline = c.sceneDetailsSnapshot(scene);
    QVariantMap changedBreakdown = sceneBaseline.value("scene").toMap()
                                      .value("breakdown").toMap();
    changedBreakdown.insert(QStringLiteral("location"), QStringLiteral("新地点"));
    require(c.updateSceneBreakdown(sceneBaseline, changedBreakdown), c.errorMessage());
    save(c);
    bool sceneMediaReviewFound = false;
    for (const QVariant& value : c.storyImpacts()) {
        const QVariantMap impact = value.toMap();
        if (impact.value("targetType") == "shot" && impact.value("shotId") == shot
            && impact.value("sourceItemId") == scene
            && impact.value("evidence").toString().contains(QStringLiteral("first.mp4"))) {
            sceneMediaReviewFound = true;
        }
    }
    require(sceneMediaReviewFound, QStringLiteral("场次变化未提示关联视频素材待复核"));
    require(c.updateScriptBlock(block, "action", "changed source"), c.errorMessage()); save(c);
    const auto impacts = c.storyImpacts();
    require(!impacts.isEmpty(), "no impact baseline");
    require(!apply(c, "split_shot", shot, "12.5") && !apply(c, "split_shot", shot, "nan"), "invalid split accepted");
    require(apply(c, "split_shot", shot, "5"), c.errorMessage());
    const auto second = id(c.shots(), 1);
    require(c.shots().size() == 2 && c.visualReferences()[0].toMap().value("shotIds").toStringList().contains(second), "reference did not follow split");
    const auto secondMediaPath = temp.filePath(QStringLiteral("second.mp4"));
    QFile secondMedia(secondMediaPath);
    require(secondMedia.open(QIODevice::WriteOnly) && secondMedia.write("second") == 6,
            QStringLiteral("无法创建第二个媒体测试文件"));
    secondMedia.close();
    require(c.importShotMediaAsset(second, QStringLiteral("video"), QUrl::fromLocalFile(secondMediaPath),
                                   QStringLiteral("video_reference")), c.errorMessage());
    require(c.shots()[0].toMap().value("design").toMap().value("durationSeconds").toDouble() == 5
        && c.shots()[1].toMap().value("design").toMap().value("durationSeconds").toDouble() == 7.5, "split duration changed");
    require(apply(c, "merge_shot", shot), c.errorMessage());
    require(c.shots().size() == 1 && c.visualReferences()[0].toMap().value("shotIds").toStringList() == QStringList{shot}, "merge reference duplicate");
    require(c.shots()[0].toMap().value("mediaAssets").toList().size() == 2,
            QStringLiteral("合并镜头时丢失了下一镜头的独立媒体关联"));
    require(apply(c, "copy_shot", shot) && c.shots().size() == 2 && id(c.shots(), 1) != shot, c.errorMessage());
    require(apply(c, "split_episode", episode, scene), c.errorMessage());
    const auto movedEpisode = id(c.episodes(), 1);
    for (const auto& previous : impacts) {
        const auto old = previous.toMap();
        for (const auto& current : c.storyImpacts()) {
            const auto now = current.toMap();
            if (now.value("id") != old.value("id")) continue;
            require(now.value("episodeId") == movedEpisode && now.value("evidence") == old.value("evidence"), "moved impact lost evidence or location");
        }
    }
    require(apply(c, "merge_episode", episode) && apply(c, "merge_scene", firstScene), c.errorMessage());
    for (const auto& value : c.storyImpacts()) {
        const auto impact = value.toMap();
        require(impact.value("episodeId") == episode && impact.value("sceneId") == firstScene, "merged impact still points to removed target");
    }
    const auto path = c.currentProjectPath();
    require(c.closeProject() && c.openProject(path) && c.shots().size() == 2, c.errorMessage());
    require(c.closeProject(), c.errorMessage());
}
} // 匿名命名空间
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests");
    QCoreApplication::setApplicationName("StoryStructureTests");
    try { verifyStructure(); verifyFailure(); verifyShotsAndImpactLocations(); std::cout << "Structure workflows and failure guards passed.\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
