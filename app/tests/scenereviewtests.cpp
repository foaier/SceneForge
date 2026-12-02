#include "../src/project/projectcontroller.h"
#include "../src/project/scenescriptchanges.h"
#include "../src/project/projectlifecycleservice.h"
#include "../src/project/projectpackageservice.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <functional>
#include <algorithm>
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
void save(ProjectController& controller, const QString& expectedStatus = QStringLiteral("saved"))
{
    controller.retrySave();
    QElapsedTimer timer;
    timer.start();
    while (controller.saveStatus() != expectedStatus && timer.elapsed() < 5000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(controller.saveStatus() == expectedStatus, controller.errorMessage());
}
void withDatabase(const QString& file, const std::function<void(QSqlDatabase&)>& work, bool readOnly = false)
{
    const auto name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(file);
        if (readOnly) db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        const bool opened = db.open();
        require(opened, db.lastError().text());
        work(db);
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement,
         const std::source_location location = std::source_location::current())
{
    QSqlQuery query(db);
    const bool success = query.exec(statement);
    require(success, query.lastError().text(), location);
}
QByteArray bytes(const QString& file)
{
    QFile input(file);
    require(input.open(QIODevice::ReadOnly), QStringLiteral("无法读取数据库"));
    return input.readAll();
}
QVariantList sceneImpacts(ProjectController& c, const QString& scene)
{
    QVariantList result;
    for (const auto& value : c.storyImpacts()) {
        const auto item = value.toMap();
        if (item.value("targetType") == "scene" && item.value("sceneId") == scene) result.append(item);
    }
    return result;
}
QVariantMap latest(ProjectController& c, const QString& scene)
{
    return c.sceneImpactSnapshot(sceneImpacts(c, scene).first().toMap().value("id").toString());
}
void verifyDetection()
{
    ProjectDraft before;
    EpisodeDraft episode;
    episode.id = "episode";
    SceneDraft a;
    a.id = "a";
    a.title = QStringLiteral("同名场次");
    SceneDraft b = a;
    b.id = "b";
    episode.scenes = {a, b};
    ScriptBlockDraft first;
    first.id = "first";
    first.sceneId = "a";
    first.blockType = "action";
    first.text = QStringLiteral("旧动作 <原文>");
    ScriptBlockDraft second = first;
    second.id = "second";
    second.text = QStringLiteral("第二段");
    second.sortOrder = 1;
    ScriptBlockDraft unrelated = first;
    unrelated.id = "unrelated";
    unrelated.sceneId = "b";
    unrelated.sortOrder = 2;
    episode.scriptBlocks = {first, second, unrelated};
    before.episodes = {episode};
    require(sceneScriptChangeImpacts(before, before).isEmpty(), QStringLiteral("未变化误报"));
    auto after = before;
    after.episodes[0].scriptBlocks[0].contentStatus = "confirmed";
    after.episodes[0].scenes[0].contentStatus = "confirmed";
    require(sceneScriptChangeImpacts(before, after).isEmpty(), QStringLiteral("确认状态被当作正文变化"));
    // 跨别场移动没有改变任何一场内部顺序，不应因全局序号变化误报。
    after.episodes[0].scriptBlocks[2].sortOrder = 0;
    after.episodes[0].scriptBlocks[0].sortOrder = 1;
    after.episodes[0].scriptBlocks[1].sortOrder = 2;
    require(sceneScriptChangeImpacts(before, after).isEmpty(), QStringLiteral("场外序号变化误报"));
    after = before;
    after.episodes[0].scriptBlocks[0].text = QStringLiteral("新对白 <保留>");
    after.episodes[0].scriptBlocks[0].blockType = "dialogue";
    auto impacts = sceneScriptChangeImpacts(before, after);
    require(impacts.size() == 1 && impacts.first().sceneId == "a" && impacts.first().targetType == "scene"
        && impacts.first().evidence.contains(QStringLiteral("旧动作 <原文>"))
        && impacts.first().evidence.contains(QStringLiteral("新对白 <保留>"))
        && impacts.first().evidence.contains(QStringLiteral("对白")), QStringLiteral("正文/类型差异缺少前后证据"));
    after = before;
    std::swap(after.episodes[0].scriptBlocks[0].sortOrder, after.episodes[0].scriptBlocks[1].sortOrder);
    impacts = sceneScriptChangeImpacts(before, after);
    require(impacts.size() == 1 && impacts.first().evidence.contains(QStringLiteral("场内顺序")), QStringLiteral("场内重排遗漏或同场重复"));
    after = before;
    after.episodes[0].scriptBlocks[0].sceneId = "b";
    impacts = sceneScriptChangeImpacts(before, after);
    require(impacts.size() == 2 && impacts[0].evidence.contains(QStringLiteral("移出"))
        && impacts[1].evidence.contains(QStringLiteral("移入")), QStringLiteral("移动段落没有同时复核原场和目标场"));
    after = before;
    after.episodes[0].scriptBlocks.removeFirst();
    impacts = sceneScriptChangeImpacts(before, after);
    require(impacts.size() == 1 && impacts.first().evidence.contains(first.text), QStringLiteral("删除丢失原文"));
    after = before;
    auto added = first;
    added.id = "added";
    added.sortOrder = 3;
    after.episodes[0].scriptBlocks.append(added);
    require(sceneScriptChangeImpacts(before, after).size() == 1, QStringLiteral("新增段落未提醒"));
    after.episodes[0].scenes.removeFirst();
    require(sceneScriptChangeImpacts(before, after).isEmpty(), QStringLiteral("已删场次仍要求复核"));
    auto newScene = a;
    newScene.id = "new-scene";
    after.episodes[0].scenes.append(newScene);
    after.episodes[0].scriptBlocks[0].sceneId = newScene.id;
    require(sceneScriptChangeImpacts(before, after).isEmpty(), QStringLiteral("新建场次伪造过期依据"));
}

void verifyWorkflow()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject(QStringLiteral("场次复核"), {}, "series")
        && c.createScene(), c.errorMessage());
    const auto path = c.currentProjectPath();
    const auto file = QDir(path).filePath("project.sqlite");
    const auto scene = c.scenes().first().toMap().value("id").toString();
    const auto episode = c.currentEpisodeId();
    const auto block = c.scriptBlocks().first().toMap().value("id").toString();
    require(c.setScriptBlockScene(block, scene) && c.updateScriptBlock(block, "action", QStringLiteral("第一版场景"))
        && c.updateSceneBreakdown(c.sceneDetailsSnapshot(scene), {{"location", QStringLiteral("手工地点")}})
        && c.setSceneContentStatus(scene, "confirmed"), c.errorMessage());
    save(c);
    require(sceneImpacts(c, scene).isEmpty(), QStringLiteral("初始化新场次不应生成过期提示"));
    const auto originalScene = c.sceneDetailsSnapshot(scene).value("scene");
    require(c.updateScriptBlock(block, "dialogue", QStringLiteral("第二版对白")), c.errorMessage());
    save(c);
    require(sceneImpacts(c, scene).size() == 1 && c.sceneDetailsSnapshot(scene).value("scene") == originalScene,
        QStringLiteral("场次未提示或被自动改写"));
    auto snapshot = latest(c, scene);
    const auto id = snapshot.value("impact").toMap().value("id").toString();
    const auto originalBlocks = c.scriptBlocks();
    const auto originalHistory = c.sceneHistory(scene);
    require(c.keepSceneImpactValues(QJsonObject::fromVariantMap(snapshot).toVariantMap()), c.errorMessage());
    require(c.sceneDetailsSnapshot(scene).value("scene") == originalScene && c.scriptBlocks() == originalBlocks
        && c.sceneHistory(scene) == originalHistory && c.saveStatus() == "saved", QStringLiteral("复核改动正式内容或历史"));
    require(!c.keepSceneImpactValues(snapshot), QStringLiteral("重复确认被接受"));
    require(c.closeProject() && c.openProject(path)
        && sceneImpacts(c, scene).first().toMap().value("reviewStatus") == "reviewed", c.errorMessage());
    require(c.setStoryImpactReviewed(id, false), c.errorMessage());
    snapshot = latest(c, scene);
    require(c.updateScriptBlock(block, "dialogue", QStringLiteral("第三版对白"))
        && !c.keepSceneImpactValues(snapshot) && !c.setStoryImpactReviewed(id, true)
        && !c.setStoryImpactIntentional(id, true, QStringLiteral("理由")), QStringLiteral("未保存变更被复核"));
    save(c);
    require(!c.keepSceneImpactValues(snapshot) && sceneImpacts(c, scene).size() == 2, QStringLiteral("新变化未拒绝旧窗口"));
    // 回到相同正文也不能抹掉期间发生的新变更记录。
    require(c.updateScriptBlock(block, "dialogue", QStringLiteral("第二版对白")), c.errorMessage());
    save(c);
    require(!c.keepSceneImpactValues(snapshot), QStringLiteral("内容回到原值后旧窗口忽略了期间的新变化"));
    snapshot = latest(c, scene);
    const auto selectedId = snapshot.value("impact").toMap().value("id").toString();
    require(c.createEpisode(QStringLiteral("第二集")) && !c.keepSceneImpactValues(snapshot)
        && c.selectEpisode(episode), c.errorMessage());
    save(c);
    require(c.keepSceneImpactValues(c.sceneImpactSnapshot(selectedId)), c.errorMessage());
    require(sceneImpacts(c, scene)[1].toMap().value("reviewStatus") == "open", QStringLiteral("复核一项顺带清除其他变化"));
    require(c.setStoryImpactReviewed(selectedId, false), c.errorMessage());
    snapshot = c.sceneImpactSnapshot(selectedId);
    withDatabase(file, [](QSqlDatabase& db) {
        sql(db, "CREATE TRIGGER reject_scene_review BEFORE UPDATE ON story_impact_findings BEGIN SELECT RAISE(ABORT,'controlled'); END");
    });
    require(!c.keepSceneImpactValues(snapshot)
        && c.sceneImpactSnapshot(selectedId).value("impact").toMap().value("reviewStatus") == "open", QStringLiteral("写入失败误报已复核"));
    withDatabase(file, [](QSqlDatabase& db) { sql(db, "DROP TRIGGER reject_scene_review"); });
    require(c.keepSceneImpactValues(snapshot), c.errorMessage());
    require(c.setStoryImpactReviewed(selectedId, false), c.errorMessage());
    snapshot = c.sceneImpactSnapshot(selectedId);
    require(c.updateSceneBreakdown(c.sceneDetailsSnapshot(scene), {{"location", QStringLiteral("新地点")}}), c.errorMessage());
    save(c);
    require(!c.keepSceneImpactValues(snapshot), QStringLiteral("编辑场次后旧复核窗口仍有效"));
    require(c.keepSceneImpactValues(c.sceneImpactSnapshot(selectedId)), c.errorMessage());
    require(c.setScriptBlockStatus(block, "confirmed"), c.errorMessage());
    const auto count = sceneImpacts(c, scene).size();
    save(c);
    require(sceneImpacts(c, scene).size() == count, QStringLiteral("确认剧本状态误报变化"));
    // 保存失败不生成影响记录，解除错误重试只生成一份。
    withDatabase(file, [](QSqlDatabase& db) {
        sql(db, "CREATE TRIGGER reject_script_save BEFORE INSERT ON script_blocks BEGIN SELECT RAISE(ABORT,'controlled'); END");
    });
    require(c.updateScriptBlock(block, "action", QStringLiteral("失败时保留的原文")), c.errorMessage());
    save(c, "failed");
    require(sceneImpacts(c, scene).size() == count, QStringLiteral("保存失败仍产生新影响记录"));
    withDatabase(file, [](QSqlDatabase& db) { sql(db, "DROP TRIGGER reject_script_save"); });
    save(c);
    require(sceneImpacts(c, scene).size() == count + 1, QStringLiteral("重试重复或遗漏影响记录"));
    const auto expected = sceneImpacts(c, scene);
    require(c.closeProject(), c.errorMessage());
    ProjectRepository repository;
    ProjectInfo source;
    QString error;
    require(repository.setLibraryRoot(temp.path(), &error) && repository.openProject(path, &source, &error), error);
    repository.closeProject();
    for (bool includeBible : {true, false}) {
        ProjectPackageContents contents;
        contents.creativeBible = includeBible;
        const auto package = temp.filePath(includeBible ? "all.sfpackage" : "partial.sfpackage");
        ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, temp.path(), &restored, &error)
            && repository.openProject(restored.path, nullptr, &error), error);
        const auto impacts = repository.loadStoryImpacts(&error);
        require(error.isEmpty() && (includeBible ? impacts == expected : impacts.isEmpty()), QStringLiteral("资料包复核记录范围错误"));
        repository.closeProject();
    }
    ProjectInfo copy;
    require(ProjectLifecycleService::duplicateProject(temp.path(), path, &copy, &error)
        && repository.openProject(copy.path, nullptr, &error) && repository.loadStoryImpacts(&error) == expected, error);
    repository.closeProject();
    require(c.openProject(path) && c.selectEpisode(episode), c.errorMessage());
    snapshot = latest(c, scene);
    require(c.removeScene(scene) && !c.keepSceneImpactValues(snapshot), c.errorMessage());
    save(c);
    require(!c.setStoryImpactReviewed(snapshot.value("impact").toMap().value("id").toString(), true), QStringLiteral("已删场次仍可确认当前值"));
    require(c.closeProject() && c.createProject(QStringLiteral("另一作品"), {}) && !c.keepSceneImpactValues(snapshot), c.errorMessage());
    require(c.closeProject(), c.errorMessage());
}

void verifyEditingOperations()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject(QStringLiteral("段落结构操作"), {})
        && c.createScene() && c.createScene(), c.errorMessage());
    const auto firstScene = c.scenes()[0].toMap().value("id").toString();
    const auto secondScene = c.scenes()[1].toMap().value("id").toString();
    const auto block = c.scriptBlocks()[0].toMap().value("id").toString();
    require(c.setScriptBlockScene(block, firstScene) && c.updateScriptBlock(block, "action", QStringLiteral("前半段后半段")), c.errorMessage());
    save(c);
    require(c.splitScriptBlock(block, 3), c.errorMessage());
    const auto split = c.scriptBlocks()[1].toMap().value("id").toString();
    save(c);
    require(sceneImpacts(c, firstScene).size() == 1 && sceneImpacts(c, secondScene).isEmpty(), QStringLiteral("拆分未定位原场次"));
    require(c.mergeScriptBlocks(block, split), c.errorMessage());
    save(c);
    require(sceneImpacts(c, firstScene).size() == 2 && c.scriptBlocks().size() == 1, QStringLiteral("合并未定位原场次"));
    require(c.setScriptBlockScene(block, secondScene), c.errorMessage());
    save(c);
    require(sceneImpacts(c, firstScene).size() == 3 && sceneImpacts(c, secondScene).size() == 1, QStringLiteral("移场没有通知双方"));
    require(c.duplicateScriptBlock(block), c.errorMessage());
    save(c);
    require(sceneImpacts(c, secondScene).size() == 2, QStringLiteral("复制段落未提示"));
    require(c.moveScriptBlock(block, 1), c.errorMessage());
    save(c);
    require(sceneImpacts(c, secondScene).size() == 3, QStringLiteral("实际重排未提示"));
    require(c.removeScriptBlock(block), c.errorMessage());
    save(c);
    require(sceneImpacts(c, secondScene).size() == 4
        && latest(c, secondScene).value("impact").toMap().value("evidence").toString().contains(QStringLiteral("前半段后半段")),
        QStringLiteral("删除未保留被删除正文"));
    require(c.closeProject(), c.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("SceneReviewTests"));
    try {
        verifyDetection();
        verifyWorkflow();
        verifyEditingOperations();
        std::cout << "Scene script changes, review snapshots, persistence and failures passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
