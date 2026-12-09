#include "../src/project/projectcontroller.h"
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
QVariantMap details()
{
    return {{"location", QStringLiteral("钟楼 <二层> / It's here")}, {"timeOfDay", QStringLiteral("第二天清晨，雨后")},
        {"setting", QStringLiteral("mixed")}, {"characters", QStringLiteral("林岚\n钟表匠")},
        {"props", QStringLiteral("旧怀表、湿信封")}, {"actionSummary", QStringLiteral("林岚拾起怀表。\n钟表匠关上窗。")},
        {"emotionalGoal", QStringLiteral("由不安转为释然")},
        {"visualToneException", QStringLiteral("本场回忆采用黑白二维线稿，沿用角色服装。")}};
}
void verifyWorkflow()
{
    QTemporaryDir temp;
    ProjectController controller;
    require(controller.setLibraryRoot(temp.path()) && controller.createProject(QStringLiteral("场次拆解"), {}, "series")
        && controller.createScene(), controller.errorMessage());
    const auto path = controller.currentProjectPath();
    const auto episodeId = controller.currentEpisodeId();
    const auto sceneId = controller.scenes().first().toMap().value("id").toString();
    const auto blockId = controller.scriptBlocks().first().toMap().value("id").toString();
    require(controller.setScriptBlockScene(blockId, sceneId) && controller.updateScriptBlock(blockId, "action", QStringLiteral("原有剧本"))
        && controller.createShot(sceneId) && controller.createVisualReference(sceneId), controller.errorMessage());
    const auto shotId = controller.shots().first().toMap().value("id").toString();
    const auto refId = controller.visualReferences().first().toMap().value("id").toString();
    require(controller.createScene(), controller.errorMessage());
    const auto otherScene = controller.scenes().last().toMap().value("id").toString();
    require(controller.createShot(otherScene) && controller.createVisualReference(otherScene), controller.errorMessage());
    const auto otherRef = controller.visualReferences().last().toMap().value("id").toString();
    require(controller.createVisualReference(otherScene), controller.errorMessage());
    const auto linkedRef = controller.visualReferences().last().toMap().value("id").toString();
    require(controller.setVisualReferenceShot(linkedRef, shotId, true), controller.errorMessage());
    save(controller);
    const auto originalShots = controller.shots();
    const auto originalBlocks = controller.scriptBlocks();
    const auto originalReferences = controller.visualReferences();
    const auto snapshot = [&] { return controller.sceneDetailsSnapshot(sceneId); };
    const auto initial = snapshot();
    require(initial.value("nextScene").toMap().value("id") == otherScene
        && initial.value("previousScene").toMap().isEmpty()
        && initial.value("scriptBlocks").toList().size() == 1, QStringLiteral("场次上下文错误"));
    for (const QVariantMap& invalid : {QVariantMap{{"setting", "unknown"}}, QVariantMap{{"location", 1}},
                                       QVariantMap{{"characters", QVariantList{QStringLiteral("林岚")}}}, QVariantMap{{"unknown", "x"}},
                                       QVariantMap{{"visualToneException", 1}},
                                       QVariantMap{{"visualToneException", QString(4001, QChar(0x753B))}}}) {
        require(!controller.updateSceneBreakdown(initial, invalid) && snapshot() == initial, QStringLiteral("接受非法字段或部分改写"));
    }
    const auto value = details();
    SceneBreakdown maxLength;
    QString boundaryError;
    require(readSceneBreakdown(QJsonObject{{QStringLiteral("visualToneException"), QString(4000, QChar(0x753B))}},
                               &maxLength, &boundaryError), boundaryError);
    require(!sceneBreakdownToJson(SceneBreakdown{}).contains(QStringLiteral("visualToneException")),
            QStringLiteral("未设置场次视觉例外时改变了旧快照形态。"));
    require(controller.updateSceneBreakdown(QJsonObject::fromVariantMap(initial).toVariantMap(), value), controller.errorMessage());
    require(snapshot().value("scene").toMap().value("breakdown").toMap() == value
        && controller.shots() == originalShots && controller.scriptBlocks() == originalBlocks
        && controller.visualReferences() == originalReferences, QStringLiteral("场次信息丢失或改动下游内容"));
    const auto storyboardContext = controller.aiStoryboardTargetSnapshot(QStringLiteral("scene"), sceneId);
    require(storyboardContext.value(QStringLiteral("valid")).toBool()
                && storyboardContext.value(QStringLiteral("contextText")).toString().contains(
                    QStringLiteral("本场视觉基调例外：") + value.value(QStringLiteral("visualToneException")).toString()),
            QStringLiteral("场次例外没有进入分镜生成上下文。"));
    save(controller);
    QSet<QString> affected;
    for (const auto& item : controller.storyImpacts()) {
        const auto impact = item.toMap();
        if (impact.value("sourceItemId") != sceneId) continue;
        affected.insert(impact.value("targetType") == "shot" ? impact.value("shotId").toString() : impact.value("visualReferenceId").toString());
        require(impact.value("reviewStatus") == "open" && impact.value("evidence").toString().contains(QStringLiteral("地点：待决定 → ")),
            QStringLiteral("缺少差异证据或错误标记复核状态"));
        if (impact.value("visualReferenceId") == linkedRef) require(impact.value("sceneId") == otherScene, QStringLiteral("跨场引用定位错误"));
    }
    require(affected == QSet<QString>{shotId, refId, linkedRef} && !affected.contains(otherRef), QStringLiteral("关联影响缺失或扩大范围"));
    const auto history = QJsonDocument::fromJson(controller.sceneHistory(sceneId).first().toMap().value("snapshot").toString().toUtf8()).object();
    require(history.value("breakdown").toObject().toVariantMap() == value, QStringLiteral("场次历史丢失字段"));
    require(controller.setSceneContentStatus(sceneId, "confirmed"), controller.errorMessage());
    require(controller.updateSceneBreakdown(snapshot(), value)
        && snapshot().value("scene").toMap().value("contentStatus") == "confirmed", QStringLiteral("无修改仍回退确认"));
    const auto stale = snapshot();
    require(controller.updateScriptBlock(blockId, "action", QStringLiteral("已修改的剧本"))
        && !controller.updateSceneBreakdown(stale, {}), QStringLiteral("旧剧本依据仍被采纳"));
    const auto beforeMove = snapshot();
    require(controller.moveScene(sceneId, 1) && !controller.updateSceneBreakdown(beforeMove, {}), QStringLiteral("重排后仍接受旧窗口"));
    const auto beforeEpisode = snapshot();
    require(controller.createEpisode(QStringLiteral("第二集")) && !controller.updateSceneBreakdown(beforeEpisode, {})
        && controller.selectEpisode(episodeId), controller.errorMessage());
    const auto wrongProject = [&] { auto item = snapshot(); item.insert("projectId", "wrong"); return item; }();
    require(!controller.updateSceneBreakdown(wrongProject, {}), QStringLiteral("接受其他作品的确认"));
    require(controller.updateSceneBreakdown(snapshot(), {}), controller.errorMessage());
    require(snapshot().value("scene").toMap().value("contentStatus") == "draft", QStringLiteral("修改未回退场次确认"));
    require(controller.updateSceneBreakdown(snapshot(), value), controller.errorMessage());
    save(controller);
    const auto expected = snapshot();
    require(controller.closeProject() && controller.openProject(path) && controller.selectEpisode(episodeId)
        && snapshot() == expected, controller.errorMessage());
    require(controller.duplicateScene(sceneId), controller.errorMessage());
    int copies = 0;
    for (const auto& scene : controller.scenes()) if (scene.toMap().value("breakdown").toMap() == value) ++copies;
    require(copies == 2 && controller.duplicateEpisode(episodeId), QStringLiteral("复制场次丢失信息"));
    copies = 0;
    for (const auto& scene : controller.scenes()) if (scene.toMap().value("breakdown").toMap() == value) ++copies;
    require(copies == 2, QStringLiteral("复制剧集丢失信息"));
    save(controller);
    require(controller.closeProject(), controller.errorMessage());

    QString error;
    ProjectRepository repository;
    ProjectInfo source;
    ProjectDraft sourceDraft;
    require(repository.setLibraryRoot(temp.path(), &error) && repository.openProject(path, &source, &error)
        && repository.loadDraft(&sourceDraft, &error), error);
    repository.closeProject();
    for (bool includeStory : {true, false}) {
        ProjectPackageContents contents;
        contents.storyAndScript = includeStory;
        const auto package = temp.filePath(includeStory ? QStringLiteral("all.sfpackage") : QStringLiteral("without-story.sfpackage"));
        ProjectInfo restored;
        ProjectDraft draft;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, temp.path(), &restored, &error)
            && repository.openProject(restored.path, nullptr, &error) && repository.loadDraft(&draft, &error), error);
        for (qsizetype i = 0; i < draft.episodes.size(); ++i) {
            for (qsizetype j = 0; j < draft.episodes[i].scenes.size(); ++j) {
                require(draft.episodes[i].scenes[j].breakdown == (includeStory ? sourceDraft.episodes[i].scenes[j].breakdown : SceneBreakdown{}),
                    QStringLiteral("资料包丢失字段或包含未选择的场次内容"));
            }
        }
        if (!includeStory) require(repository.loadHistory("episode", draft.episodes.first().id, &error).isEmpty(), QStringLiteral("未选场次内容从历史泄露"));
        repository.closeProject();
    }
    ProjectInfo copy;
    ProjectDraft copied;
    require(ProjectLifecycleService::duplicateProject(temp.path(), path, &copy, &error)
        && repository.openProject(copy.path, nullptr, &error) && repository.loadDraft(&copied, &error), error);
    require(copied.episodes.first().scenes.last().breakdown == sourceDraft.episodes.first().scenes.last().breakdown, QStringLiteral("作品复制丢失信息"));
    auto invalidDraft = copied;
    invalidDraft.episodes.first().scenes.first().breakdown.setting = QStringLiteral("bad");
    require(!repository.saveDraft(invalidDraft, &error), QStringLiteral("仓库接受非法内外景"));
    repository.closeProject();
}

void verifyMigrationAndFailures()
{
    QTemporaryDir temp;
    ProjectController controller;
    require(controller.setLibraryRoot(temp.path()) && controller.createProject(QStringLiteral("旧场次"), {})
        && controller.createScene(), controller.errorMessage());
    const auto path = controller.currentProjectPath();
    const auto id = controller.scenes().first().toMap().value("id").toString();
    require(controller.updateSceneTitle(id, QStringLiteral("保留的场次")), controller.errorMessage());
    save(controller);
    const auto original = controller.sceneDetailsSnapshot(id);
    require(controller.closeProject(), controller.errorMessage());
    const auto file = QDir(path).filePath(QStringLiteral("project.sqlite"));
    withDatabase(file, [](QSqlDatabase& db) {
        sql(db, "DROP TABLE IF EXISTS voice_authorizations"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sound_cues"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS dialogue_lines"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS voice_profiles"));
        sql(db, QStringLiteral("DROP TABLE shot_media_assets"));
        sql(db, QStringLiteral("DROP TABLE media_assets"));
        sql(db, QStringLiteral("DROP TABLE scene_bible_items"));
        sql(db, QStringLiteral("ALTER TABLE scenes DROP COLUMN breakdown_json"));
        sql(db, "DROP TABLE IF EXISTS edit_sequence_history"); sql(db, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(db, "DROP TABLE IF EXISTS subtitle_tracks"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, QStringLiteral("PRAGMA user_version=16"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN design_candidates_json"));
        sql(db, QStringLiteral("ALTER TABLE visual_references DROP COLUMN assets_json"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN workflow_status"));
    });
    require(controller.openProject(path) && controller.sceneDetailsSnapshot(id) == original, controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());
    const auto backups = QDir(QDir(path).filePath(QStringLiteral("backups/migrations"))).entryInfoList(
        {QStringLiteral("before-schema-17-*.sqlite")}, QDir::Files);
    require(backups.size() == 1, QStringLiteral("迁移前备份缺失"));
    withDatabase(backups.first().absoluteFilePath(), [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("PRAGMA user_version") && query.next() && query.value(0).toInt() == 16, QStringLiteral("备份版本错误"));
        require(query.exec("SELECT title FROM scenes") && query.next() && query.value(0) == QStringLiteral("保留的场次"), QStringLiteral("原件内容未保留"));
    }, true);
    // 用已存在同名列模拟升级失败，验证事务回滚与重试。
    withDatabase(file, [](QSqlDatabase& db) { sql(db, "DROP TABLE IF EXISTS edit_sequence_history"); sql(db, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(db, "DROP TABLE IF EXISTS subtitle_tracks"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, QStringLiteral("PRAGMA user_version=16")); });
    const auto beforeFailure = bytes(file);
    require(!controller.openProject(path) && bytes(file) == beforeFailure, QStringLiteral("迁移失败仍改动原件"));
    withDatabase(file, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("PRAGMA user_version") && query.next() && query.value(0).toInt() == 16, QStringLiteral("失败仍提升版本"));
        query.finish();
        sql(db, "DROP TABLE IF EXISTS voice_authorizations"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sound_cues"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS dialogue_lines"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS voice_profiles"));
        sql(db, QStringLiteral("DROP TABLE shot_media_assets"));
        sql(db, QStringLiteral("DROP TABLE media_assets"));
        sql(db, QStringLiteral("DROP TABLE scene_bible_items"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN design_candidates_json"));
        sql(db, QStringLiteral("ALTER TABLE visual_references DROP COLUMN assets_json"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN workflow_status"));
        sql(db, QStringLiteral("ALTER TABLE scenes DROP COLUMN breakdown_json"));
    });
    require(controller.openProject(path), controller.errorMessage());
    withDatabase(file, [](QSqlDatabase& db) {
        sql(db, QStringLiteral("CREATE TRIGGER reject_scene_save BEFORE INSERT ON scenes BEGIN SELECT RAISE(ABORT,'controlled failure'); END"));
    });
    require(controller.updateSceneBreakdown(controller.sceneDetailsSnapshot(id), details()), controller.errorMessage());
    save(controller, QStringLiteral("failed"));
    require(controller.saveStatus() == "failed" && controller.sceneDetailsSnapshot(id).value("scene").toMap().value("breakdown").toMap() == details(),
        QStringLiteral("保存失败丢失草稿或错误报告成功"));
    withDatabase(file, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("SELECT breakdown_json FROM scenes") && query.next() && query.value(0) == "{}", QStringLiteral("失败仍写入部分内容"));
        query.finish();
        sql(db, QStringLiteral("DROP TRIGGER reject_scene_save"));
    });
    save(controller);
    require(controller.closeProject() && controller.openProject(path)
        && controller.sceneDetailsSnapshot(id).value("scene").toMap().value("breakdown").toMap() == details(), controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());
    for (const auto& json : {QStringLiteral("[]"), QStringLiteral("{broken"), QStringLiteral("{\"setting\":\"invalid\"}"),
                             QStringLiteral("{\"props\":false}"), QStringLiteral("{\"futureField\":\"x\"}")}) {
        withDatabase(file, [&](QSqlDatabase& db) {
            QSqlQuery query(db);
            query.prepare(QStringLiteral("UPDATE scenes SET breakdown_json=?"));
            query.addBindValue(json);
            const bool success = query.exec();
            require(success, query.lastError().text());
        });
        const auto damaged = bytes(file);
        require(!controller.openProject(path) && !controller.hasOpenProject() && bytes(file) == damaged,
            QStringLiteral("损坏字段被静默清空或接受"));
    }
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("SceneDetailsTests"));
    try {
        verifyWorkflow();
        verifyMigrationAndFailures();
        std::cout << "Scene details, history, context validation, impacts, packages and migration passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
