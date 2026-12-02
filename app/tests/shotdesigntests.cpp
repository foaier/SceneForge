#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/projectlifecycleservice.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <iostream>
#include <functional>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool value, const QString& error, const std::source_location location = std::source_location::current())
{
    if (!value) throw std::runtime_error(QStringLiteral("测试行 %1：%2").arg(location.line()).arg(error).toStdString());
}
void save(ProjectController& controller, const std::source_location location = std::source_location::current())
{
    controller.retrySave();
    QElapsedTimer timer;
    timer.start();
    while (controller.saveStatus() != QStringLiteral("saved") && timer.elapsed() < 5000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(controller.saveStatus() == QStringLiteral("saved"), controller.errorMessage(), location);
}
QVariantMap find(const QVariantList& list, const QString& id)
{
    for (const auto& value : list) if (value.toMap().value(QStringLiteral("id")).toString() == id) return value.toMap();
    return {};
}
void withDatabase(const QString& projectPath, const std::function<void(QSqlDatabase&)>& work)
{
    const auto name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(QDir(projectPath).filePath(QStringLiteral("project.sqlite")));
        require(db.open(), db.lastError().text());
        work(db);
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
}

void verifyWorkflow()
{
    QTemporaryDir temp;
    ProjectController controller;
    const auto library = temp.filePath(QStringLiteral("作品库"));
    require(controller.setLibraryRoot(library) && controller.createProject(QStringLiteral("镜头设计"), {}, QStringLiteral("series"))
        && controller.createScene(), controller.errorMessage());
    const auto projectPath = controller.currentProjectPath();
    const auto projectId = controller.currentProjectId();
    const auto episodeId = controller.currentEpisodeId();
    const auto sceneId = controller.scenes().first().toMap().value(QStringLiteral("id")).toString();
    const auto blockId = controller.scriptBlocks().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId), controller.errorMessage());
    const auto shotId = controller.shots().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId) && controller.createVisualReference(sceneId)
        && controller.createBibleItem(QStringLiteral("character"), QStringLiteral("林岚"), QStringLiteral("主角")), controller.errorMessage());
    const auto bibleId = controller.bibleItems().first().toMap().value(QStringLiteral("id")).toString();
    const auto referenceId = controller.visualReferences().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.setShotScriptBlock(shotId, blockId, true) && controller.setShotBibleReference(shotId, bibleId, true)
        && controller.setVisualReferenceShot(referenceId, shotId, true), controller.errorMessage());
    save(controller);
    const auto referenceBefore = controller.visualReferences();
    const auto snapshot = [&] { return find(controller.shots(), shotId); };
    const QVariantMap design{{"shotSize", QStringLiteral("近景")}, {"composition", QStringLiteral("三分构图")},
        {"cameraAngle", QStringLiteral("低机位")}, {"cameraMovement", QStringLiteral("缓慢推进")},
        {"subject", QStringLiteral("林岚与旧钟")}, {"action", QStringLiteral("抬手拨动指针")},
        {"emotion", QStringLiteral("迟疑")}, {"soundNotes", QStringLiteral("钟声渐弱")}, {"durationSeconds", 3.5}};
    const auto description = QStringLiteral("暮色中，她伸手触碰旧钟。");
    const auto qmlSnapshot = QJsonObject::fromVariantMap(snapshot()).toVariantMap();
    require(controller.updateShotDesign(projectId, episodeId, qmlSnapshot, description, design), controller.errorMessage());
    require(snapshot().value("design").toMap() == design && snapshot().value("description") == description,
        QStringLiteral("专业字段未完整写入"));
    save(controller);
    bool impactFound = false;
    for (const auto& value : controller.storyImpacts()) {
        const auto impact = value.toMap();
        if (impact.value("sourceItemId") == shotId && impact.value("visualReferenceId") == referenceId) impactFound = true;
    }
    require(impactFound && controller.visualReferences() == referenceBefore, QStringLiteral("设计变化未提示复核或修改了参考"));
    const auto history = QJsonDocument::fromJson(controller.episodeHistory().first().toMap().value("snapshot").toString().toUtf8()).object();
    require(history.value("shots").toArray().first().toObject().value("design").toObject().toVariantMap() == design,
        QStringLiteral("历史快照丢失设计字段"));

    const auto baseline = snapshot();
    for (const QVariant& invalid : {QVariant(-1.0), QVariant(QStringLiteral("3秒")), QVariant(true),
                                   QVariant(std::numeric_limits<double>::infinity())}) {
        auto bad = design;
        bad.insert(QStringLiteral("durationSeconds"), invalid);
        require(!controller.updateShotDesign(projectId, episodeId, baseline, QStringLiteral("不应采用"), bad)
            && snapshot() == baseline, QStringLiteral("无效时长被接受或部分改写了镜头"));
    }
    auto unknown = design;
    unknown.insert(QStringLiteral("unknown"), 1);
    require(!controller.updateShotDesign(projectId, episodeId, baseline, description, unknown)
        && !controller.updateShotDesign(QStringLiteral("wrong"), episodeId, baseline, description, design)
        && !controller.updateShotDesign(projectId, QStringLiteral("wrong"), baseline, description, design)
        && snapshot() == baseline, QStringLiteral("无效字段或过期上下文被接受"));
    require(controller.setShotContentStatus(shotId, QStringLiteral("confirmed")), controller.errorMessage());
    const auto confirmed = snapshot();
    require(controller.updateShotDesign(projectId, episodeId, confirmed, description, design)
        && snapshot().value("contentStatus") == QStringLiteral("confirmed"), QStringLiteral("未改动的设计丢失确认状态"));
    require(controller.updateShot(shotId, QStringLiteral("手动修改描述"), description + QStringLiteral("风吹过。"))
        && snapshot().value("design").toMap() == design
        && snapshot().value("contentStatus") == QStringLiteral("draft"), controller.errorMessage());
    require(!controller.updateShotDesign(projectId, episodeId, confirmed, description, design), QStringLiteral("过期设计覆盖新描述"));
    const auto beforeMove = snapshot();
    require(!controller.moveShot(shotId, -1) && !controller.moveShot(shotId, 2)
        && controller.moveShot(shotId, 1), controller.errorMessage());
    require(snapshot().value("id") == beforeMove.value("id") && snapshot().value("sortOrder").toInt() == 1
        && snapshot().value("design") == beforeMove.value("design")
        && snapshot().value("scriptBlockIds") == beforeMove.value("scriptBlockIds")
        && snapshot().value("bibleItemIds") == beforeMove.value("bibleItemIds")
        && controller.visualReferences() == referenceBefore, QStringLiteral("重排改变镜头身份或关联"));
    require(!controller.updateShotDesign(projectId, episodeId, beforeMove, description, design), QStringLiteral("重排后旧编辑窗口仍覆盖镜头"));
    save(controller);
    const auto expected = controller.shots();
    require(controller.closeProject() && controller.openProject(projectPath) && controller.shots() == expected, controller.errorMessage());
    require(controller.duplicateScene(sceneId), controller.errorMessage());
    int designedShots = 0;
    for (const auto& value : controller.shots()) if (value.toMap().value("design").toMap() == design) ++designedShots;
    require(designedShots == 2, QStringLiteral("复制场次丢失镜头设计"));
    require(controller.duplicateEpisode(episodeId), controller.errorMessage());
    designedShots = 0;
    for (const auto& value : controller.shots()) if (value.toMap().value("design").toMap() == design) ++designedShots;
    require(designedShots == 2 && controller.currentEpisodeId() != episodeId, QStringLiteral("复制剧集丢失镜头设计"));
    save(controller);
    require(controller.closeProject(), controller.errorMessage());

    ProjectRepository reader;
    QString error;
    ProjectInfo source;
    require(reader.setLibraryRoot(library, &error) && reader.openProject(projectPath, &source, &error), error);
    ProjectDraft sourceDraft;
    require(reader.loadDraft(&sourceDraft, &error), error);
    auto invalidDraft = sourceDraft;
    invalidDraft.episodes[0].shots[0].design.durationSeconds = -2;
    require(!reader.saveDraft(invalidDraft, &error), QStringLiteral("存储接受无效镜头设计"));
    reader.closeProject();
    for (bool includeShots : {true, false}) {
        ProjectPackageContents contents;
        contents.storyboard = includeShots;
        const auto package = temp.filePath(includeShots ? QStringLiteral("full.sfpackage") : QStringLiteral("without-shots.sfpackage"));
        ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, library, &restored, &error)
            && reader.openProject(restored.path, nullptr, &error), error);
        ProjectDraft draft;
        require(reader.loadDraft(&draft, &error), error);
        require(includeShots ? draft.episodes[0].shots[1].design == sourceDraft.episodes[0].shots[1].design
            : draft.episodes[0].shots.isEmpty(), QStringLiteral("打包恢复未遵循分镜范围或丢失设计字段"));
        reader.closeProject();
    }
    ProjectInfo copy;
    require(ProjectLifecycleService::duplicateProject(library, projectPath, &copy, &error)
        && reader.openProject(copy.path, nullptr, &error), error);
    ProjectDraft copied;
    require(reader.loadDraft(&copied, &error)
        && copied.episodes[0].shots[1].design == sourceDraft.episodes[0].shots[1].design, error);
    reader.closeProject();
}

void verifyMigration()
{
    QTemporaryDir temp;
    ProjectController controller;
    require(controller.setLibraryRoot(temp.path()) && controller.createProject(QStringLiteral("旧镜头"), {})
        && controller.createScene(), controller.errorMessage());
    const auto sceneId = controller.scenes().first().toMap().value("id").toString();
    require(controller.createShot(sceneId), controller.errorMessage());
    const auto shotId = controller.shots().first().toMap().value("id").toString();
    const auto path = controller.currentProjectPath();
    require(controller.updateShot(shotId, QStringLiteral("原镜头"), QStringLiteral("原始画面描述")), controller.errorMessage());
    save(controller);
    require(controller.closeProject(), controller.errorMessage());
    withDatabase(path, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("ALTER TABLE shots DROP COLUMN design_json"))
            && query.exec(QStringLiteral("ALTER TABLE visual_references DROP COLUMN assets_json"))
            && query.exec(QStringLiteral("DROP TABLE scene_bible_items"))
            && query.exec(QStringLiteral("ALTER TABLE scenes DROP COLUMN breakdown_json"))
            && query.exec(QStringLiteral("PRAGMA user_version=14")), query.lastError().text());
    });
    require(controller.openProject(path), controller.errorMessage());
    const auto shot = controller.shots().first().toMap();
    require(shot.value("id") == shotId && shot.value("description") == QStringLiteral("原始画面描述")
        && shot.value("design").toMap() == shotDesignToJson(ShotDesign{}).toVariantMap(), QStringLiteral("迁移改变旧镜头或伪造设计字段"));
    require(controller.closeProject(), controller.errorMessage());
    const auto backups = QDir(QDir(path).filePath(QStringLiteral("backups/migrations")))
        .entryInfoList({QStringLiteral("before-schema-15-*.sqlite")}, QDir::Files);
    require(backups.size() == 1, QStringLiteral("迁移没有生成备份"));
    const auto beforeBadData = [&] {
        QFile file(QDir(path).filePath(QStringLiteral("project.sqlite")));
        require(file.open(QIODevice::ReadOnly), QStringLiteral("数据库不可读"));
        return file.readAll();
    };
    withDatabase(path, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 19,
            QStringLiteral("未升级到当前 v19"));
        require(query.exec(QStringLiteral("UPDATE shots SET design_json='[]'")), query.lastError().text());
    });
    const auto corruptBytes = beforeBadData();
    require(!controller.openProject(path) && !controller.hasOpenProject()
        && beforeBadData() == corruptBytes, QStringLiteral("损坏设计被忽略或静默清空"));
    withDatabase(path, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("UPDATE shots SET design_json='{}'"))
            && query.exec(QStringLiteral("PRAGMA user_version=14")), query.lastError().text());
    });
    const auto malformedBytes = beforeBadData();
    require(!controller.openProject(path) && beforeBadData() == malformedBytes,
        QStringLiteral("迁移失败没有回滚或更改了源库"));
    withDatabase(path, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 14,
            QStringLiteral("失败迁移仍更新版本"));
    });
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("ShotDesignTests"));
    try {
        verifyWorkflow();
        verifyMigration();
        std::cout << "Shot fields, stable ordering, history, package roundtrip and migration passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
