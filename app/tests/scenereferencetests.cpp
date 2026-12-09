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
QString addBible(ProjectController& c, const QString& type, const QString& name)
{
    require(c.createBibleItem(type, name, QStringLiteral("保留说明 <原文>")), c.errorMessage());
    for (const auto& value : c.bibleItems()) {
        const auto item = value.toMap();
        if (item.value("itemType") == type && item.value("name") == name) return item.value("id").toString();
    }
    throw std::runtime_error("missing item");
}
QStringList links(ProjectController& c, const QString& scene)
{
    return c.sceneDetailsSnapshot(scene).value("scene").toMap().value("bibleItemIds").toStringList();
}
void verifyWorkflow()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject(QStringLiteral("场次关联"), {}, "series")
        && c.createScene(), c.errorMessage());
    const auto path = c.currentProjectPath();
    const auto episode = c.currentEpisodeId();
    const auto scene = c.scenes().first().toMap().value("id").toString();
    const auto character = addBible(c, "character", QStringLiteral("林岚"));
    require(c.updateBibleItemDetail(character, "appearance", QStringLiteral("蓝色外套")), c.errorMessage());
    const auto location = addBible(c, "location", QStringLiteral("钟楼"));
    const auto prop = addBible(c, "prop", QStringLiteral("钟楼"));
    const auto rule = addBible(c, "story_rule", QStringLiteral("规则"));
    const QVariantMap prose{{"characters", QStringLiteral("手写人物，不自动替换")}, {"location", QStringLiteral("未定地点")}};
    const auto initial = c.sceneDetailsSnapshot(scene);
    require(initial.value("bibleChoices").toList().size() == 3, QStringLiteral("可选类型错误"));
    for (const QVariantList& invalid : {QVariantList{character, character}, QVariantList{QStringLiteral("foreign-id")},
                                      QVariantList{rule}, QVariantList{42}, QVariantList{QStringLiteral("")}}) {
        require(!c.updateSceneDetails(initial, prose, invalid) && c.sceneDetailsSnapshot(scene) == initial,
            QStringLiteral("非法关联被接受或部分写入"));
    }
    require(c.updateSceneDetails(initial, prose, {prop, character, location}), c.errorMessage());
    require(links(c, scene).size() == 3 && c.updateSceneBreakdown(c.sceneDetailsSnapshot(scene), prose)
        && links(c, scene).size() == 3, QStringLiteral("原场次编辑入口清除了关联"));
    require(c.setSceneContentStatus(scene, "confirmed")
        && c.updateSceneDetails(c.sceneDetailsSnapshot(scene), prose, {location, prop, character})
        && c.sceneDetailsSnapshot(scene).value("scene").toMap().value("contentStatus") == "confirmed",
        QStringLiteral("相同选择改变确认状态"));
    require(c.createShot(scene) && c.createVisualReference(scene), c.errorMessage());
    const auto shot = c.shots().first().toMap().value("id").toString();
    const auto reference = c.visualReferences().first().toMap().value("id").toString();
    require(c.setShotBibleReference(shot, character, true) && c.setVisualReferenceBibleItem(reference, character, true)
        && c.createScene(), c.errorMessage());
    const auto otherScene = c.scenes().last().toMap().value("id").toString();
    require(c.createShot(otherScene) && c.createVisualReference(otherScene), c.errorMessage());
    const auto unrelatedShot = c.shots().last().toMap().value("id").toString();
    const auto unrelatedReference = c.visualReferences().last().toMap().value("id").toString();
    save(c);
    const auto beforeRename = c.sceneDetailsSnapshot(scene);
    require(c.updateBibleItem(character, QStringLiteral("林岚新名"), QStringLiteral("更新说明"))
        && !c.updateSceneDetails(beforeRename, {}, {}), c.errorMessage());
    require(links(c, scene).contains(character)
        && c.sceneDetailsSnapshot(scene).value("scene").toMap().value("contentStatus") == "draft"
        && c.sceneDetailsSnapshot(scene).value("scene").toMap().value("breakdown").toMap().value("characters") == prose.value("characters"),
        QStringLiteral("设定改名破坏身份或覆盖文字"));
    save(c);
    QSet<QString> targets;
    QString sceneImpact;
    for (const auto& value : c.storyImpacts()) {
        const auto item = value.toMap();
        if (item.value("sourceItemId") != character) continue;
        const auto type = item.value("targetType").toString();
        if (type == "unsupported_asset") continue;
        const auto target = type == "scene" ? item.value("sceneId").toString()
            : type == "shot" ? item.value("shotId").toString() : item.value("visualReferenceId").toString();
        require(!targets.contains(target) && target != unrelatedShot && target != unrelatedReference, QStringLiteral("重复或扩大影响"));
        targets.insert(target);
        require(item.value("evidence").toString().contains(QStringLiteral("林岚新名"))
            && item.value("evidence").toString().contains(QStringLiteral("外观：蓝色外套")),
            QStringLiteral("去重丢失设定前后证据或详情未转换为可读文本"));
        if (type == "scene") {
            sceneImpact = item.value("id").toString();
            require(item.value("evidence").toString().contains(QStringLiteral("林岚新名"))
                && item.value("evidence").toString().contains(QStringLiteral("保留说明 <原文>")), QStringLiteral("缺少前后证据"));
        }
    }
    require(targets == QSet<QString>{scene, shot, reference}, QStringLiteral("关联影响缺失"));
    require(c.setStoryImpactReviewed(sceneImpact, true) && c.setBibleItemCertaintyStatus(character, "confirmed"), c.errorMessage());
    save(c);
    int sceneCount = 0;
    for (const auto& value : c.storyImpacts()) {
        const auto item = value.toMap();
        if (item.value("sourceItemId") != character || item.value("targetType") != "scene") continue;
        ++sceneCount;
        if (item.value("id") == sceneImpact) require(item.value("reviewStatus") == "reviewed", QStringLiteral("原复核丢失"));
        else require(item.value("reviewStatus") == "open"
            && item.value("evidence").toString().contains(QStringLiteral("（确定）")), QStringLiteral("新变化沿用旧复核或证据不明"));
    }
    require(sceneCount == 2, QStringLiteral("新变化没有独立提示"));
    auto stale = c.sceneDetailsSnapshot(scene);
    const auto extra = addBible(c, "prop", QStringLiteral("新增道具"));
    require(!c.updateSceneDetails(stale, {}, {}), QStringLiteral("新增设定没有使旧候选失效"));
    stale = c.sceneDetailsSnapshot(scene);
    require(c.removeBibleItem(extra) && !c.updateSceneDetails(stale, {}, {}), QStringLiteral("删除设定没有使旧候选失效"));
    save(c);
    const auto snapshot = c.sceneDetailsSnapshot(scene);
    const auto history = QJsonDocument::fromJson(c.sceneHistory(scene).first().toMap().value("snapshot").toString().toUtf8()).object();
    require(history.value("bibleItemIds").toArray().size() == 3, QStringLiteral("历史缺少关联"));
    require(c.closeProject() && c.openProject(path) && c.sceneDetailsSnapshot(scene) == snapshot, c.errorMessage());
    bool reviewedRestored = false;
    for (const auto& value : c.storyImpacts()) {
        const auto finding = value.toMap();
        if (finding.value("id") == sceneImpact) reviewedRestored = finding.value("reviewStatus") == "reviewed";
    }
    require(reviewedRestored, QStringLiteral("场次影响复核状态重开后丢失"));
    require(c.duplicateScene(scene) && links(c, c.scenes()[1].toMap().value("id").toString()) == links(c, scene)
        && c.duplicateEpisode(episode), c.errorMessage());
    for (const auto& value : c.scenes()) {
        const auto item = value.toMap();
        if (item.value("breakdown").toMap().value("characters") == prose.value("characters"))
            require(item.value("bibleItemIds").toStringList().size() == 3, QStringLiteral("复制场次或集丢失关联"));
    }
    save(c);
    require(c.closeProject(), c.errorMessage());
    ProjectRepository repository;
    ProjectInfo source;
    ProjectDraft draft;
    QString error;
    require(repository.setLibraryRoot(temp.path(), &error) && repository.openProject(path, &source, &error), error);
    repository.closeProject();
    for (int scope = 0; scope < 3; ++scope) {
        ProjectPackageContents contents;
        contents.storyAndScript = scope != 1;
        contents.creativeBible = scope != 2;
        const auto package = temp.filePath(QString::number(scope) + ".sfpackage");
        ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, temp.path(), &restored, &error)
            && repository.openProject(restored.path, nullptr, &error) && repository.loadDraft(&draft, &error), error);
        require(draft.episodes.first().scenes.first().bibleItemIds.size() == (scope == 0 ? 3 : 0), QStringLiteral("资料包关联范围错误"));
        const auto sceneHistory = repository.loadHistory("scene", scene, &error);
        if (scope == 2) {
            require(!sceneHistory.isEmpty(), QStringLiteral("排除设定误删场次文字历史"));
            for (const auto& revision : sceneHistory) {
                const auto json = QJsonDocument::fromJson(revision.toMap().value("snapshot").toString().toUtf8()).object();
                require(!json.contains("bibleItemIds"), QStringLiteral("历史残留已排除设定身份"));
            }
            require(draft.episodes.first().scenes.first().breakdown.characters == prose.value("characters").toString(), QStringLiteral("排除设定清空手写文字"));
        }
        if (scope == 1) require(sceneHistory.isEmpty(), QStringLiteral("排除故事仍泄露历史"));
        repository.closeProject();
    }
    ProjectInfo copied;
    require(ProjectLifecycleService::duplicateProject(temp.path(), path, &copied, &error)
        && repository.openProject(copied.path, nullptr, &error) && repository.loadDraft(&draft, &error)
        && draft.episodes.first().scenes.first().bibleItemIds.size() == 3, error);
    draft.episodes.first().scenes.first().bibleItemIds.append(rule);
    require(!repository.saveDraft(draft, &error), QStringLiteral("仓库接受不支持的关联类型"));
    repository.closeProject();
    require(c.openProject(path) && c.selectEpisode(episode), c.errorMessage());
    stale = c.sceneDetailsSnapshot(scene);
    require(c.removeBibleItem(character) && !c.updateSceneDetails(stale, {}, {}) && !links(c, scene).contains(character), c.errorMessage());
    save(c);
    bool deletedEvidence = false;
    for (const auto& value : c.storyImpacts()) {
        const auto item = value.toMap();
        if (item.value("sourceItemId") == character && item.value("targetType") == "scene"
            && item.value("changeSummary").toString().contains(QStringLiteral("已删除"))) {
            deletedEvidence = item.value("evidence").toString().contains(QStringLiteral("林岚新名"));
        }
    }
    require(deletedEvidence && c.closeProject() && c.openProject(path) && links(c, scene).size() == 2, c.errorMessage());
    require(c.updateSceneDetails(c.sceneDetailsSnapshot(scene), prose, {}) && links(c, scene).isEmpty(), c.errorMessage());
    save(c);
    require(c.closeProject(), c.errorMessage());
}

// 使用真实旧 CHECK 约束与旧复核记录验证升级，不仅修改版本号。
void prepareVersion17(const QString& file)
{
    withDatabase(file, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("SELECT sql FROM sqlite_master WHERE name='story_impact_findings'") && query.next(), QStringLiteral("缺少影响表"));
        auto ddl = query.value(0).toString();
        query.finish();
        ddl.replace(",'scene'", "");
        ddl.replace(", 'scene'", "");
        require(!ddl.contains("'scene'"), QStringLiteral("旧版本样例仍允许新目标类型"));
        sql(db, "DROP TABLE IF EXISTS voice_authorizations"); sql(db, "DROP TABLE IF EXISTS sound_cues");
        sql(db, "DROP TABLE IF EXISTS dialogue_lines");
        sql(db, "DROP TABLE IF EXISTS voice_profiles");
        sql(db, "DROP TABLE shot_media_assets");
        sql(db, "DROP TABLE media_assets");
        sql(db, "DROP TABLE scene_bible_items");
        sql(db, "DROP TABLE story_impact_findings");
        sql(db, ddl);
        sql(db, "CREATE INDEX story_impact_source_created ON story_impact_findings(source_item_id,created_at)");
        sql(db, "INSERT INTO story_impact_findings(impact_id,source_item_id,source_item_name,change_summary,target_type,evidence,"
            "assessment_status,review_status,reason,created_at,updated_at) VALUES('legacy','source','原设定','变化','shot',"
            "'原始证据','located','intentional','原始理由','old-created','old-updated')");
        sql(db, "DROP TABLE IF EXISTS edit_sequence_history"); sql(db, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(db, "DROP TABLE IF EXISTS subtitle_tracks"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=17");
        sql(db, "ALTER TABLE shots DROP COLUMN design_candidates_json");
        sql(db, "ALTER TABLE visual_references DROP COLUMN assets_json");
        sql(db, "ALTER TABLE shots DROP COLUMN workflow_status");
    });
}
void verifyMigrationAndFailure()
{
    QTemporaryDir temp;
    ProjectController c;
    require(c.setLibraryRoot(temp.path()) && c.createProject(QStringLiteral("关联迁移"), {}) && c.createScene(), c.errorMessage());
    const auto path = c.currentProjectPath();
    const auto file = QDir(path).filePath("project.sqlite");
    const auto scene = c.scenes().first().toMap().value("id").toString();
    const auto item = addBible(c, "character", QStringLiteral("人物"));
    save(c);
    require(c.closeProject(), c.errorMessage());
    prepareVersion17(file);
    withDatabase(file, [](QSqlDatabase& db) { sql(db, "CREATE TABLE story_impact_findings_v18(blocked TEXT)"); });
    const auto before = bytes(file);
    require(!c.openProject(path) && bytes(file) == before, QStringLiteral("迁移失败未回滚原文件"));
    withDatabase(file, [](QSqlDatabase& db) {
        require(!db.tables().contains("scene_bible_items"), QStringLiteral("失败迁移残留关联表"));
        QSqlQuery query(db);
        require(query.exec("PRAGMA user_version") && query.next() && query.value(0).toInt() == 17, QStringLiteral("失败仍提高版本"));
        query.finish();
        sql(db, "DROP TABLE story_impact_findings_v18");
    });
    require(c.openProject(path) && links(c, scene).isEmpty(), c.errorMessage());
    withDatabase(file, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("PRAGMA user_version") && query.next() && query.value(0).toInt() == 64, QStringLiteral("迁移版本错误"));
        require(query.exec("SELECT evidence,review_status,reason,created_at,updated_at FROM story_impact_findings WHERE impact_id='legacy'")
            && query.next() && query.value(0) == QStringLiteral("原始证据") && query.value(1) == "intentional"
            && query.value(2) == QStringLiteral("原始理由") && query.value(3) == "old-created" && query.value(4) == "old-updated",
            QStringLiteral("升级改变旧复核内容或时间"));
    });
    const auto backups = QDir(QDir(path).filePath("backups/migrations")).entryInfoList({"before-schema-18-*.sqlite"}, QDir::Files);
    require(!backups.isEmpty(), QStringLiteral("缺少迁移备份"));
    withDatabase(backups.last().absoluteFilePath(), [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("PRAGMA user_version") && query.next() && query.value(0).toInt() == 17
            && !db.tables().contains("scene_bible_items"), QStringLiteral("备份不是原始版本"));
    }, true);
    QString savedBreakdown;
    withDatabase(file, [&](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("SELECT breakdown_json FROM scenes") && query.next(), QStringLiteral("无法读取保存前场次"));
        savedBreakdown = query.value(0).toString();
        query.finish();
        sql(db, "CREATE TRIGGER reject_reference BEFORE INSERT ON scene_bible_items BEGIN SELECT RAISE(ABORT,'controlled'); END");
    });
    require(c.updateSceneDetails(c.sceneDetailsSnapshot(scene), {{"characters", QStringLiteral("失败时保留草稿")}}, {item}), c.errorMessage());
    save(c, "failed");
    require(links(c, scene).contains(item), QStringLiteral("保存失败丢失草稿"));
    withDatabase(file, [&](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec("SELECT breakdown_json FROM scenes") && query.next() && query.value(0) == savedBreakdown, QStringLiteral("关联失败仍部分写入文字"));
        require(query.exec("SELECT COUNT(*) FROM scene_bible_items") && query.next() && query.value(0).toInt() == 0, QStringLiteral("关联部分写入"));
        query.finish();
        sql(db, "DROP TRIGGER reject_reference");
    });
    save(c);
    require(c.closeProject() && c.openProject(path) && links(c, scene).contains(item) && c.closeProject(), c.errorMessage());
    withDatabase(file, [](QSqlDatabase& db) { sql(db, "INSERT INTO scene_bible_items VALUES('missing-scene','missing-item')"); });
    const auto damaged = bytes(file);
    require(!c.openProject(path) && !c.hasOpenProject() && bytes(file) == damaged, QStringLiteral("孤立关联被静默接受或改写"));
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("SceneReferenceTests"));
    try {
        verifyWorkflow();
        verifyMigrationAndFailure();
        std::cout << "Scene Bible references, impacts, packages, history and migration passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
