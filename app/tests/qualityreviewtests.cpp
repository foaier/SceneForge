#include "../src/project/projectcontroller.h"
#include "../src/project/projectlifecycleservice.h"
#include "../src/project/projectpackageservice.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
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
QVariantMap finding(const ProjectController& controller, const QString& code = QStringLiteral("shot_action_missing"))
{
    for (const auto& value : controller.qualityReport().value("findings").toList()) {
        if (value.toMap().value("code") == code) return value.toMap();
    }
    return {};
}

void verifySoundFindingUsesAvailableAudio()
{
    QTemporaryDir directory;
    require(directory.isValid(), QStringLiteral("无法创建对白声音测试目录。"));
    ProjectController controller;
    require(controller.setLibraryRoot(directory.path())
        && controller.createProject(QStringLiteral("对白声音检查"), {}, QStringLiteral("single_short"))
        && controller.createScene(), controller.errorMessage());
    const QString sceneId = controller.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId), controller.errorMessage());
    const QString shotId = controller.shots().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createScriptBlock(QStringLiteral("dialogue"), sceneId), controller.errorMessage());
    const QVariantMap block = controller.scriptBlocks().first().toMap();
    const QString blockId = block.value(QStringLiteral("id")).toString();
    require(controller.updateScriptBlock(blockId, QStringLiteral("dialogue"), QStringLiteral("你好？"))
        && controller.setShotScriptBlock(shotId, blockId, true), controller.errorMessage());

    const QString sourcePath = directory.filePath(QStringLiteral("对白.wav"));
    QFile source(sourcePath);
    const QByteArray payload("SceneForge audio fixture; codec is intentionally not probed.");
    require(source.open(QIODevice::WriteOnly) && source.write(payload) == payload.size(), source.errorString());
    source.close();
    require(controller.importShotMediaAsset(shotId, QStringLiteral("audio"), QUrl::fromLocalFile(sourcePath),
                                             QStringLiteral("dialogue")), controller.errorMessage());
    const QVariantMap asset = controller.mediaAssets().first().toMap();
    require(asset.value(QStringLiteral("available")).toBool(), QStringLiteral("测试对白音频未成功导入。"));
    const QString projectFile = QDir(controller.currentProjectPath())
        .filePath(asset.value(QStringLiteral("relativePath")).toString());

    require(controller.runStoryboardCheck(controller.currentProjectId(), QStringLiteral("shot"), shotId),
            controller.errorMessage());
    require(finding(controller, QStringLiteral("shot_sound_missing")).isEmpty(),
            QStringLiteral("存在可用对白音频时仍提示声音信息缺失。"));

    require(QFile::remove(projectFile), QStringLiteral("无法模拟对白音频文件缺失。"));
    require(!controller.mediaAssets().first().toMap().value(QStringLiteral("available")).toBool(),
            QStringLiteral("缺失文件仍报告为可用。"));
    require(controller.runStoryboardCheck(controller.currentProjectId(), QStringLiteral("shot"), shotId),
            controller.errorMessage());
    require(!finding(controller, QStringLiteral("shot_sound_missing")).isEmpty(),
            QStringLiteral("关联音频文件缺失时没有恢复声音提示。"));

    controller.runQualityCheck();
    require(!finding(controller, QStringLiteral("shot_sound_missing")).isEmpty(),
            QStringLiteral("综合质量检查忽略了缺失的对白音频文件。"));
}

void withDatabase(const QString& file, const std::function<void(QSqlDatabase&)>& work, bool readOnly = false)
{
    const auto name = QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        auto db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), name);
        db.setDatabaseName(file);
        if (readOnly) db.setConnectOptions(QStringLiteral("QSQLITE_OPEN_READONLY"));
        require(db.open(), db.lastError().text());
        work(db);
        db.close();
    }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& command,
         const std::source_location location = std::source_location::current())
{
    QSqlQuery query(db);
    const bool success = query.exec(command);
    require(success, query.lastError().text(), location);
}
QByteArray bytes(const QString& file)
{
    QFile source(file);
    require(source.open(QIODevice::ReadOnly), source.errorString());
    return source.readAll();
}
void verifyWorkflowAndPackages()
{
    QTemporaryDir directory;
    ProjectController controller;
    require(controller.setLibraryRoot(directory.path()) && controller.createProject(QStringLiteral("有意变化"), {})
        && controller.createScene(), controller.errorMessage());
    const auto sceneId = controller.scenes().first().toMap().value("id").toString();
    require(controller.createShot(sceneId), controller.errorMessage());
    const auto shotId = controller.shots().first().toMap().value("id").toString();
    const auto projectId = controller.currentProjectId();
    const auto projectPath = controller.currentProjectPath();
    const auto dbPath = QDir(projectPath).filePath(QStringLiteral("project.sqlite"));
    const auto beforeShots = controller.shots();
    const auto beforeBlocks = controller.scriptBlocks();
    require(controller.runStoryboardCheck(projectId, "shot", shotId), controller.errorMessage());
    const auto baseline = finding(controller);
    const auto id = baseline.value("id").toString();
    require(!id.isEmpty(), QStringLiteral("缺少可复核提示"));
    require(!controller.setQualityFindingIntentional(projectId, baseline, QStringLiteral(" \n\t　 "))
        && !controller.setQualityFindingStatus(id, "intentional") && finding(controller).value("status").toString().isEmpty(),
        QStringLiteral("没有理由仍记录了有意变化"));
    const auto reason = QStringLiteral("有意保持静止，等待钟声。\n角色说：It's quiet. <不是标记>");
    require(controller.setQualityFindingIntentional(projectId, baseline, QStringLiteral("  ") + reason + QStringLiteral(" \n")), controller.errorMessage());
    require(finding(controller).value("status") == "intentional" && finding(controller).value("reviewReason") == reason
        && controller.qualityReport().value("scope").toMap().value("targetId") == shotId
        && controller.shots() == beforeShots && controller.scriptBlocks() == beforeBlocks, QStringLiteral("复核改动内容、范围或丢失理由"));
    require(!controller.setQualityFindingIntentional(projectId, baseline, QStringLiteral("旧窗口的迟到理由")), QStringLiteral("旧复核快照覆盖新记录"));
    auto current = finding(controller);
    require(controller.setQualityFindingIntentional(projectId, current, reason + QStringLiteral("补充说明")), controller.errorMessage());
    require(controller.setQualityFindingStatus(id, "ignored") && finding(controller).value("reviewReason").toString().isEmpty(), QStringLiteral("切换忽略仍沿用有意理由"));
    require(controller.setQualityFindingStatus(id, "open") && finding(controller).value("status").toString().isEmpty(), QStringLiteral("无法撤销复核"));
    require(controller.setQualityFindingIntentional(projectId, finding(controller), reason), controller.errorMessage());
    save(controller);
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    controller.runQualityCheck();
    require(finding(controller).value("status") == "intentional" && finding(controller).value("reviewReason") == reason,
        QStringLiteral("重开或切换范围丢失理由"));
    require(!controller.setQualityFindingIntentional(projectId, finding(controller, "scene_goal_missing"), reason),
        QStringLiteral("分镜入口接受了不支持的剧本提示"));
    current = finding(controller);
    require(!controller.setQualityFindingIntentional(QStringLiteral("other-project"), current, reason), QStringLiteral("接受过期作品"));
    withDatabase(dbPath, [](QSqlDatabase& db) {
        sql(db, QStringLiteral("CREATE TRIGGER reject_quality_review BEFORE INSERT ON quality_finding_reviews "
                               "BEGIN SELECT RAISE(ABORT,'controlled write failure'); END"));
    });
    require(!controller.setQualityFindingIntentional(projectId, current, QStringLiteral("写入失败的新理由"))
        && finding(controller) == current, QStringLiteral("写入失败仍报告成功或改动原复核"));
    withDatabase(dbPath, [](QSqlDatabase& db) { sql(db, QStringLiteral("DROP TRIGGER reject_quality_review")); });
    require(controller.updateShot(shotId, QStringLiteral("镜头 1"), QStringLiteral("画面依据已经修改"))
        && !controller.setQualityFindingIntentional(projectId, current, reason), QStringLiteral("依据变化后仍接受旧确认"));
    require(controller.runStoryboardCheck(projectId, "shot", shotId), controller.errorMessage());
    require(finding(controller).value("status").toString().isEmpty()
        && finding(controller).value("reviewReason").toString().isEmpty(), QStringLiteral("新依据沿用旧有意变化"));
    require(controller.setQualityFindingIntentional(projectId, finding(controller), reason), controller.errorMessage());
    const auto currentId = finding(controller).value("id").toString();
    save(controller);
    require(controller.closeProject(), controller.errorMessage());

    QString error;
    ProjectRepository repository;
    ProjectInfo source;
    require(repository.setLibraryRoot(directory.path(), &error)
        && repository.openProject(projectPath, &source, &error), error);
    const auto sourceReviews = repository.loadQualityFindingReviews(&error);
    require(error.isEmpty() && sourceReviews.value(currentId).toMap().value("reviewReason") == reason, error);
    repository.closeProject();
    for (bool allContents : {true, false}) {
        ProjectPackageContents contents;
        contents.storyboard = allContents;
        const auto package = directory.filePath(allContents ? QStringLiteral("all.sfpackage") : QStringLiteral("partial.sfpackage"));
        ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, directory.path(), &restored, &error)
            && repository.openProject(restored.path, nullptr, &error), error);
        const auto reviews = repository.loadQualityFindingReviews(&error);
        require(error.isEmpty() && (allContents ? reviews == sourceReviews : reviews.isEmpty()), QStringLiteral("资料包理由保留或排除范围错误"));
        repository.closeProject();
    }
    ProjectInfo copy;
    require(ProjectLifecycleService::duplicateProject(directory.path(), projectPath, &copy, &error)
        && repository.openProject(copy.path, nullptr, &error), error);
    require(repository.loadQualityFindingReviews(&error) == sourceReviews, QStringLiteral("作品复制丢失复核理由"));
    repository.closeProject();
    require(controller.openProject(projectPath), controller.errorMessage());
    require(controller.runStoryboardCheck(projectId, "shot", shotId) && controller.setQualityFindingStatus(currentId, "open"), controller.errorMessage());
    require(finding(controller).value("reviewReason").toString().isEmpty(), QStringLiteral("撤销后仍显示理由"));
    save(controller);
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    controller.runQualityCheck();
    require(finding(controller).value("status").toString().isEmpty(), QStringLiteral("撤销没有持久化"));
    require(controller.closeProject(), controller.errorMessage());
}
void verifyMigrationAndFailure()
{
    QTemporaryDir directory;
    ProjectRepository repository;
    ProjectInfo project;
    QString error;
    require(repository.setLibraryRoot(directory.path(), &error)
        && repository.createProject(QStringLiteral("旧质量复核"), {}, QStringLiteral("single_short"), &project, &error), error);
    repository.closeProject();
    const auto file = QDir(project.path).filePath(QStringLiteral("project.sqlite"));
    const auto ignored = QString(64, QLatin1Char('a'));
    const auto addressed = QString(64, QLatin1Char('b'));
    withDatabase(file, [&](QSqlDatabase& db) {
        sql(db, "DROP TABLE IF EXISTS voice_authorizations"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sound_cues"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS dialogue_lines"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS voice_profiles"));
        sql(db, QStringLiteral("DROP TABLE shot_media_assets"));
        sql(db, QStringLiteral("DROP TABLE media_assets"));
        sql(db, QStringLiteral("DROP TABLE quality_finding_reviews"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN design_candidates_json"));
        sql(db, QStringLiteral("ALTER TABLE visual_references DROP COLUMN assets_json"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN workflow_status"));
        sql(db, QStringLiteral("DROP TABLE scene_bible_items"));
        sql(db, QStringLiteral("ALTER TABLE scenes DROP COLUMN breakdown_json"));
        sql(db, QStringLiteral("CREATE TABLE quality_finding_reviews(finding_id TEXT PRIMARY KEY, "
                               "status TEXT NOT NULL CHECK(status IN ('ignored','addressed')),updated_at TEXT NOT NULL)"));
        sql(db, QStringLiteral("INSERT INTO quality_finding_reviews VALUES('%1','ignored','old-time-a'),('%2','addressed','old-time-b')").arg(ignored, addressed));
        sql(db, "DROP TABLE IF EXISTS edit_sequence_history"); sql(db, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(db, "DROP TABLE IF EXISTS subtitle_tracks"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, QStringLiteral("PRAGMA user_version=15"));
    });
    require(repository.openProject(project.path, nullptr, &error), error);
    const auto reviews = repository.loadQualityFindingReviews(&error);
    require(error.isEmpty() && reviews.size() == 2 && reviews.value(ignored).toMap().value("status") == "ignored"
        && reviews.value(addressed).toMap().value("status") == "addressed"
        && reviews.value(ignored).toMap().value("reviewReason").toString().isEmpty(), QStringLiteral("升级丢失旧复核或伪造理由"));
    repository.closeProject();
    const auto backupDirectory = QDir(QDir(project.path).filePath(QStringLiteral("backups/migrations")));
    const auto backups = backupDirectory.entryInfoList({QStringLiteral("before-schema-16-*.sqlite")}, QDir::Files);
    require(backups.size() == 1, QStringLiteral("v16 升级没有迁移前备份"));
    withDatabase(backups.first().absoluteFilePath(), [&](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 15, QStringLiteral("备份不是原版本"));
        require(query.exec(QStringLiteral("SELECT updated_at FROM quality_finding_reviews WHERE finding_id='%1'").arg(ignored))
            && query.next() && query.value(0) == QStringLiteral("old-time-a"), QStringLiteral("备份丢失原复核"));
    }, true);
    withDatabase(file, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 67, QStringLiteral("版本未升级"));
        require(query.exec(QStringLiteral("SELECT updated_at FROM quality_finding_reviews ORDER BY finding_id"))
            && query.next() && query.value(0) == QStringLiteral("old-time-a"), QStringLiteral("升级修改原记录时间"));
        query.finish();
        sql(db, "DROP TABLE IF EXISTS voice_authorizations"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sound_cues"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS dialogue_lines"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS voice_profiles"));
        sql(db, QStringLiteral("DROP TABLE shot_media_assets"));
        sql(db, QStringLiteral("DROP TABLE media_assets"));
        sql(db, QStringLiteral("CREATE TABLE quality_finding_reviews_v16(blocked TEXT)"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN design_candidates_json"));
        sql(db, QStringLiteral("ALTER TABLE visual_references DROP COLUMN assets_json"));
        sql(db, QStringLiteral("ALTER TABLE shots DROP COLUMN workflow_status"));
        sql(db, QStringLiteral("DROP TABLE scene_bible_items"));
        sql(db, QStringLiteral("ALTER TABLE scenes DROP COLUMN breakdown_json"));
        sql(db, "DROP TABLE IF EXISTS edit_sequence_history"); sql(db, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(db, "DROP TABLE IF EXISTS subtitle_tracks"); sql(db, QStringLiteral("PRAGMA user_version=15"));
    });
    const auto before = bytes(file);
    require(!repository.openProject(project.path, nullptr, &error) && !repository.hasOpenProject()
        && bytes(file) == before, QStringLiteral("迁移失败未回滚或修改原库"));
    withDatabase(file, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 15, QStringLiteral("失败仍提升版本"));
        query.finish();
        sql(db, QStringLiteral("DROP TABLE quality_finding_reviews_v16"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs"));
    });
    require(repository.openProject(project.path, nullptr, &error), error);
    require(!repository.setQualityFindingStatus(ignored, "intentional", &error, QStringLiteral("\n　\t")), QStringLiteral("存储接受空理由"));
    repository.closeProject();
    withDatabase(file, [&](QSqlDatabase& db) {
        sql(db, QStringLiteral("PRAGMA ignore_check_constraints=ON"));
        sql(db, QStringLiteral("UPDATE quality_finding_reviews SET status='intentional',review_reason='　' WHERE finding_id='%1'").arg(ignored));
    });
    require(repository.openProject(project.path, nullptr, &error), error);
    require(repository.loadQualityFindingReviews(&error).isEmpty() && !error.isEmpty(), QStringLiteral("损坏记录静默报告为已确认"));
    repository.closeProject();
}

void verifySequenceFindingReviewIsRevisionScoped()
{
    QTemporaryDir directory;
    require(directory.isValid(), QStringLiteral("无法创建剪辑检查状态测试目录。"));
    ProjectController controller;
    require(controller.setLibraryRoot(directory.path())
        && controller.createProject(QStringLiteral("剪辑问题状态"), {}, QStringLiteral("single_short")), controller.errorMessage());
    const auto versionId = controller.createEditSequence(controller.editSequenceSnapshot(), QStringLiteral("检查版"),
        QStringLiteral("中文"), 25, 1, 1920, 1080);
    require(!versionId.isEmpty(), controller.errorMessage());
    const auto baseline = controller.editSequenceSnapshot(versionId);
    const auto findingId = QString(64, QLatin1Char('e'));
    const QVariantMap finding{{"id", findingId}, {"category", "video"}, {"message", QStringLiteral("工作台状态测试提示")},
        {"firstFrame", 0}, {"endFrame", 1}, {"sequenceFrame", 0}};
    require(controller.recordSequenceReviewRun(baseline, 0, 10, {finding}, {{"videoMethod", "测试方法"}})
        .value("ready").toBool(), controller.errorMessage());
    require(!controller.setSequenceFindingReviewStatus(baseline, QString(64, QLatin1Char('f')), QStringLiteral("ignored")),
        QStringLiteral("存储接受了不属于工作台的问题身份"));
    require(controller.setSequenceFindingReviewStatus(baseline, findingId, QStringLiteral("intentional"),
        QStringLiteral("画面和声音均已人工复核，有意保留静音。")), controller.errorMessage());
    auto response = controller.sequenceFindingReviewStatuses({findingId});
    require(response.value("ready").toBool()
        && response.value("statuses").toMap().value(findingId).toMap().value("status") == "intentional"
        && response.value("statuses").toMap().value(findingId).toMap().value("reviewReason")
            == QStringLiteral("画面和声音均已人工复核，有意保留静音。"), QStringLiteral("剪辑检查状态或理由没有保存"));

    require(controller.renameEditSequence(baseline, QStringLiteral("改过的检查版")), controller.errorMessage());
    require(!controller.setSequenceFindingReviewStatus(baseline, findingId, QStringLiteral("open")),
        QStringLiteral("旧剪辑修订仍能覆盖成片检查状态"));
    response = controller.sequenceFindingReviewStatuses({findingId});
    require(response.value("ready").toBool()
        && response.value("statuses").toMap().value(findingId).toMap().value("status") == "intentional",
        QStringLiteral("拒绝旧修订操作时意外覆盖了保存状态"));

    const auto projectPath = controller.currentProjectPath();
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    response = controller.sequenceFindingReviewStatuses({findingId});
    require(response.value("ready").toBool()
        && response.value("statuses").toMap().value(findingId).toMap().value("status") == "intentional",
        QStringLiteral("重开作品后剪辑问题状态丢失"));
    require(!controller.setSequenceFindingReviewStatus(controller.editSequenceSnapshot(versionId), findingId,
        QStringLiteral("open")), QStringLiteral("新修订接受了旧工作台提示身份"));
    response = controller.sequenceFindingReviewStatuses({findingId});
    require(response.value("ready").toBool()
        && response.value("statuses").toMap().value(findingId).toMap().value("status") == "intentional",
        QStringLiteral("重新打开后旧修订的复核状态不应被拒绝操作清除"));
}

void verifySequenceReviewWorkspacePersistenceAndPackages()
{
    QTemporaryDir directory;
    ProjectController controller;
    require(controller.setLibraryRoot(directory.path())
        && controller.createProject(QStringLiteral("版本问题工作台"), {}, QStringLiteral("single_short")), controller.errorMessage());
    const auto versionId = controller.createEditSequence(controller.editSequenceSnapshot(), QStringLiteral("工作台版"),
        QStringLiteral("中文"), 25, 1, 1920, 1080);
    require(!versionId.isEmpty(), controller.errorMessage());
    const auto baseline = controller.editSequenceSnapshot(versionId);
    const auto revisionId = baseline.value("sequence").toMap().value("revisionId").toString();
    const auto firstId = QString(64, QLatin1Char('1'));
    const auto secondId = QString(64, QLatin1Char('2'));
    const auto makeFinding = [](const QString& id, qint64 first, qint64 end, const QString& message) {
        return QVariantMap{{"id", id}, {"category", "video"}, {"message", message},
            {"firstFrame", first}, {"endFrame", end}, {"sequenceFrame", first}, {"editTargets", QVariantList{}}};
    };
    const QVariantMap method{{"videoMethod", "测试帧检查方法"}, {"playbackCompleted", true}};
    auto result = controller.recordSequenceReviewRun(baseline, 0, 100,
        {makeFinding(firstId, 99, 101, QStringLiteral("黑帧提示"))}, method);
    require(result.value("ready").toBool() && result.value("runs").toList().size() == 1
        && result.value("findings").toList().size() == 1, QStringLiteral("首次检查批次未保存"));
    result = controller.recordSequenceReviewRun(baseline, 100, 200,
        {makeFinding(firstId, 99, 101, QStringLiteral("黑帧提示")), makeFinding(secondId, 150, 152, QStringLiteral("比例提示"))}, method);
    require(result.value("ready").toBool() && result.value("runs").toList().size() == 2
        && result.value("findings").toList().size() == 2
        && result.value("findings").toList().first().toMap().value("checkedRanges").toList().size() == 2,
        QStringLiteral("跨区间提示未合并或检查范围未保留"));
    result = controller.recordSequenceReviewRun(baseline, 100, 200, {}, method);
    require(result.value("ready").toBool() && result.value("runs").toList().size() == 2
        && result.value("findings").toList().size() == 1,
        QStringLiteral("空结果重跑未原子替换同区间批次"));
    require(controller.setSequenceFindingReviewStatus(baseline, firstId, QStringLiteral("ignored")), controller.errorMessage());
    result = controller.sequenceReviewWorkspace(baseline);
    require(result.value("findings").toList().first().toMap().value("reviewStatus") == QStringLiteral("ignored"),
        QStringLiteral("工作台没有合并问题复核状态"));
    require(controller.setSequenceFindingReviewStatus(baseline, firstId, QStringLiteral("open")), controller.errorMessage());
    result = controller.sequenceReviewWorkspace(baseline);
    require(result.value("findings").toList().first().toMap().value("reviewStatus").toString().isEmpty(),
        QStringLiteral("重新打开没有从持久工作台状态移除"));
    require(controller.setSequenceFindingReviewStatus(baseline, firstId, QStringLiteral("ignored")), controller.errorMessage());
    const auto projectPath = controller.currentProjectPath();
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    result = controller.sequenceReviewWorkspace(controller.editSequenceSnapshot(versionId));
    require(result.value("ready").toBool() && result.value("runs").toList().size() == 2
        && result.value("findings").toList().size() == 1
        && result.value("findings").toList().first().toMap().value("reviewStatus") == QStringLiteral("ignored"),
        QStringLiteral("关闭重开后区间明细或复核状态丢失"));
    auto stale = controller.editSequenceSnapshot(versionId);
    require(controller.renameEditSequence(stale, QStringLiteral("新工作台修订")), controller.errorMessage());
    require(!controller.recordSequenceReviewRun(stale, 200, 210, {}, method).value("ready").toBool(),
        QStringLiteral("过期修订仍接受检查批次"));
    require(controller.closeProject(), controller.errorMessage());

    QString error;
    ProjectRepository repository;
    ProjectInfo source;
    require(repository.setLibraryRoot(directory.path(), &error) && repository.openProject(projectPath, &source, &error), error);
    const auto sourceWorkspace = repository.loadSequenceReviewWorkspace(versionId, revisionId, &error);
    require(error.isEmpty() && sourceWorkspace.value("runs").toList().size() == 2, error);
    repository.closeProject();
    for (const bool includeAll : {true, false}) {
        ProjectPackageContents contents;
        contents.storyboard = includeAll;
        const auto packagePath = directory.filePath(includeAll ? QStringLiteral("workspace-all.sfpackage") : QStringLiteral("workspace-partial.sfpackage"));
        ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, packagePath, contents, &error)
            && ProjectPackageService::restorePackage(packagePath, directory.path(), &restored, &error)
            && repository.openProject(restored.path, nullptr, &error), error);
        const auto restoredWorkspace = repository.loadSequenceReviewWorkspace(versionId, revisionId, &error);
        require(error.isEmpty() && (includeAll ? restoredWorkspace.value("runs").toList().size() == 2
                                                : restoredWorkspace.value("runs").toList().isEmpty()),
            QStringLiteral("资料包工作台保留／排除范围错误"));
        repository.closeProject();
    }
}

void verifySequenceReviewWorkspaceSchemaMigration()
{
    QTemporaryDir directory;
    ProjectRepository repository;
    ProjectInfo project;
    QString error;
    require(repository.setLibraryRoot(directory.path(), &error)
        && repository.createProject(QStringLiteral("工作台 v63 迁移"), {}, QStringLiteral("single_short"), &project, &error), error);
    repository.closeProject();
    const auto databasePath = QDir(project.path).filePath(QStringLiteral("project.sqlite"));
    withDatabase(databasePath, [](QSqlDatabase& db) {
        sql(db, QStringLiteral("PRAGMA foreign_keys=OFF"));
        sql(db, QStringLiteral("CREATE TABLE bible_items_v65 ("
            "item_id TEXT PRIMARY KEY, item_type TEXT NOT NULL CHECK(item_type IN "
            "('project_position','story_rule','era','character','location','relationship','prop','visual_tone','continuity_fact')), "
            "name TEXT NOT NULL, description TEXT NOT NULL DEFAULT '', "
            "content_status TEXT NOT NULL DEFAULT 'draft' CHECK(content_status IN ('draft','confirmed')), "
            "certainty_status TEXT NOT NULL DEFAULT 'provisional' CHECK(certainty_status IN ('confirmed','provisional','undecided','immutable')), "
            "details_json TEXT NOT NULL DEFAULT '{}', references_json TEXT NOT NULL DEFAULT '[]', "
            "created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"));
        sql(db, QStringLiteral("INSERT INTO bible_items_v65 SELECT item_id,item_type,name,description,content_status,certainty_status,details_json,references_json,created_at,updated_at FROM bible_items"));
        sql(db, QStringLiteral("DROP TABLE bible_items"));
        sql(db, QStringLiteral("ALTER TABLE bible_items_v65 RENAME TO bible_items"));
        sql(db, QStringLiteral("CREATE UNIQUE INDEX bible_items_type_name ON bible_items(item_type,name COLLATE NOCASE)"));
        QSqlQuery episode(db);
        require(episode.exec(QStringLiteral("SELECT episode_id FROM episodes LIMIT 1")) && episode.next(),
            QStringLiteral("v65 迁移夹具缺少分集"));
        const QString episodeId = episode.value(0).toString();
        episode.finish();
        QSqlQuery legacyItem(db);
        legacyItem.prepare(QStringLiteral("INSERT INTO bible_items(item_id,item_type,name,description,content_status,certainty_status,details_json,references_json,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?,?,?)"));
        legacyItem.addBindValue(QStringLiteral("legacy-character")); legacyItem.addBindValue(QStringLiteral("character"));
        legacyItem.addBindValue(QStringLiteral("Existing character")); legacyItem.addBindValue(QStringLiteral("kept"));
        legacyItem.addBindValue(QStringLiteral("confirmed")); legacyItem.addBindValue(QStringLiteral("confirmed"));
        legacyItem.addBindValue(QStringLiteral("{}")); legacyItem.addBindValue(QStringLiteral("[]"));
        legacyItem.addBindValue(QStringLiteral("before")); legacyItem.addBindValue(QStringLiteral("before"));
        require(legacyItem.exec(), legacyItem.lastError().text());
        legacyItem.finish();
        QSqlQuery legacyReference(db);
        legacyReference.prepare(QStringLiteral("INSERT INTO episode_bible_items(episode_id,item_id,created_at) VALUES(?,?,?)"));
        legacyReference.addBindValue(episodeId); legacyReference.addBindValue(QStringLiteral("legacy-character"));
        legacyReference.addBindValue(QStringLiteral("before"));
        require(legacyReference.exec(), legacyReference.lastError().text());
        legacyReference.finish();
        sql(db, QStringLiteral("DROP TABLE sequence_review_runs"));
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, QStringLiteral("PRAGMA user_version=63"));
        sql(db, QStringLiteral("PRAGMA foreign_keys=ON"));
    });
    require(repository.openProject(project.path, nullptr, &error), error);
    repository.closeProject();
    withDatabase(databasePath, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 67,
            QStringLiteral("v63 工作台迁移没有升级到当前 schema v67"));
        require(query.exec(QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' AND name='sequence_review_runs'"))
            && query.next() && query.value(0).toInt() == 1, QStringLiteral("工作台迁移未建表"));
        require(query.exec(QStringLiteral("SELECT name,description FROM bible_items WHERE item_id='legacy-character'"))
            && query.next() && query.value(0).toString() == QStringLiteral("Existing character")
            && query.value(1).toString() == QStringLiteral("kept"),
            QStringLiteral("v65→v66 迁移丢失或改写了既有作品设定"));
        require(query.exec(QStringLiteral("SELECT count(*) FROM episode_bible_items WHERE item_id='legacy-character'"))
            && query.next() && query.value(0).toInt() == 1, QStringLiteral("v65→v66 迁移丢失了作品设定引用"));
        require(query.exec(QStringLiteral("PRAGMA foreign_key_check")) && !query.next(),
            QStringLiteral("v65→v66 迁移后作品设定外键无效"));
        QSqlQuery schema(db);
        require(schema.exec(QStringLiteral("SELECT sql FROM sqlite_master WHERE type='table' AND name='bible_items'"))
            && schema.next(), QStringLiteral("无法读取迁移后的作品设定表约束"));
        const QString bibleSchema = schema.value(0).toString();
        schema.finish();
        QSqlQuery glossary(db);
        glossary.prepare(QStringLiteral("INSERT INTO bible_items(item_id,item_type,name,description,content_status,certainty_status,details_json,references_json,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?,?,?)"));
        glossary.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces));
        glossary.addBindValue(QStringLiteral("localization_term")); glossary.addBindValue(QStringLiteral("dawn"));
        glossary.addBindValue(QStringLiteral("")); glossary.addBindValue(QStringLiteral("draft")); glossary.addBindValue(QStringLiteral("provisional"));
        glossary.addBindValue(QStringLiteral("{}")); glossary.addBindValue(QStringLiteral("[]"));
        glossary.addBindValue(QStringLiteral("test")); glossary.addBindValue(QStringLiteral("test"));
        require(glossary.exec(), QStringLiteral("v66 作品数据库不接受本地化词条类型：")
            + glossary.lastError().text() + QStringLiteral("；当前表定义：") + bibleSchema);
        glossary.finish();
        const auto insertTerm = [&db](const QString& id, const QString& sourceLanguage,
                                      const QString& targetLanguage) {
            QSqlQuery term(db);
            term.prepare(QStringLiteral("INSERT INTO bible_items(item_id,item_type,name,description,content_status,certainty_status,details_json,references_json,created_at,updated_at) VALUES(?,?,?,?,?,?,?,?,?,?)"));
            term.addBindValue(id);
            term.addBindValue(QStringLiteral("localization_term"));
            term.addBindValue(QStringLiteral("天亮"));
            term.addBindValue(QStringLiteral(""));
            term.addBindValue(QStringLiteral("draft"));
            term.addBindValue(QStringLiteral("provisional"));
            term.addBindValue(QString::fromUtf8("{\"sourceLanguage\":\"%1\",\"targetLanguage\":\"%2\"}")
                                  .arg(sourceLanguage, targetLanguage));
            term.addBindValue(QStringLiteral("[]"));
            term.addBindValue(QStringLiteral("test"));
            term.addBindValue(QStringLiteral("test"));
            return term.exec();
        };
        require(insertTerm(QStringLiteral("term-en"), QStringLiteral("Chinese"), QStringLiteral("English")),
            QStringLiteral("v67 索引拒绝首个本地化方向：") + db.lastError().text());
        require(insertTerm(QStringLiteral("term-fr"), QStringLiteral("Chinese"), QStringLiteral("French")),
            QStringLiteral("相同原文无法建立第二种目标语言：") + db.lastError().text());
        require(!insertTerm(QStringLiteral("term-en-duplicate"), QStringLiteral("Chinese"), QStringLiteral("English")),
            QStringLiteral("相同原文和语言方向的重复本地化词条未被拒绝"));
    });
    const auto backups = QDir(QDir(project.path).filePath(QStringLiteral("backups/migrations")))
        .entryInfoList({QStringLiteral("before-schema-64-*.sqlite")}, QDir::Files);
    require(backups.size() == 1, QStringLiteral("v63 到 v64 迁移没有精确保存迁移前备份"));
    withDatabase(backups.first().absoluteFilePath(), [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 63,
            QStringLiteral("v64 迁移备份不是 v63"));
        require(query.exec(QStringLiteral("SELECT count(*) FROM sqlite_master WHERE type='table' AND name='sequence_review_runs'"))
            && query.next() && query.value(0).toInt() == 0, QStringLiteral("迁移前备份已含工作台表"));
    }, true);
    const auto subtitleBackups = QDir(QDir(project.path).filePath(QStringLiteral("backups/migrations")))
        .entryInfoList({QStringLiteral("before-schema-65-*.sqlite")}, QDir::Files);
    require(subtitleBackups.size() == 1, QStringLiteral("v64 到 v65 字幕迁移没有精确保存迁移前备份"));
    withDatabase(subtitleBackups.first().absoluteFilePath(), [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 64,
            QStringLiteral("v65 字幕迁移备份不是 v64"));
    }, true);
    const auto localizationBackups = QDir(QDir(project.path).filePath(QStringLiteral("backups/migrations")))
        .entryInfoList({QStringLiteral("before-schema-66-*.sqlite")}, QDir::Files);
    require(localizationBackups.size() == 1, QStringLiteral("v65 本地化词条迁移没有精确保存迁移前备份"));
    withDatabase(localizationBackups.first().absoluteFilePath(), [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 65,
            QStringLiteral("v66 本地化词条迁移备份不是 v65"));
    }, true);
    const auto localizationIdentityBackups = QDir(QDir(project.path).filePath(QStringLiteral("backups/migrations")))
        .entryInfoList({QStringLiteral("before-schema-67-*.sqlite")}, QDir::Files);
    require(localizationIdentityBackups.size() == 1, QStringLiteral("v66 本地化身份迁移没有创建唯一迁移前备份"));
    withDatabase(localizationIdentityBackups.first().absoluteFilePath(), [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 66,
            QStringLiteral("v67 本地化身份迁移备份不是 v66"));
    }, true);
}

void verifyLocalizationIdentityByLanguageDirection()
{
    QTemporaryDir directory;
    require(directory.isValid(), QStringLiteral("无法创建本地化词条身份测试目录"));
    ProjectController controller;
    require(controller.setLibraryRoot(directory.path())
        && controller.createProject(QStringLiteral("Localization identity"), {}), controller.errorMessage());
    require(controller.createBibleItem(QStringLiteral("localization_term"), QStringLiteral("天亮"), {}),
        controller.errorMessage());
    const QString englishId = controller.bibleItems().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.updateBibleItemDetail(englishId, QStringLiteral("sourceLanguage"), QStringLiteral("中文"))
        && controller.updateBibleItemDetail(englishId, QStringLiteral("targetLanguage"), QStringLiteral("English"))
        && controller.updateBibleItemDetail(englishId, QStringLiteral("translatedTerm"), QStringLiteral("dawn")),
        controller.errorMessage());
    require(controller.createBibleItem(QStringLiteral("localization_term"), QStringLiteral("天亮"), {}),
        controller.errorMessage());
    QString frenchId;
    for (const QVariant& value : controller.bibleItems()) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("name")) == QStringLiteral("天亮")
            && item.value(QStringLiteral("id")).toString() != englishId) frenchId = item.value(QStringLiteral("id")).toString();
    }
    require(!frenchId.isEmpty()
        && controller.updateBibleItemDetail(frenchId, QStringLiteral("sourceLanguage"), QStringLiteral("中文"))
        && controller.updateBibleItemDetail(frenchId, QStringLiteral("targetLanguage"), QStringLiteral("French"))
        && controller.updateBibleItemDetail(frenchId, QStringLiteral("translatedTerm"), QStringLiteral("aube")),
        controller.errorMessage());
    require(controller.createBibleItem(QStringLiteral("localization_term"), QStringLiteral("天亮"), {}),
        controller.errorMessage());
    QString duplicateId;
    for (const QVariant& value : controller.bibleItems()) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("name")) == QStringLiteral("天亮")
            && item.value(QStringLiteral("id")).toString() != englishId
            && item.value(QStringLiteral("id")).toString() != frenchId) duplicateId = item.value(QStringLiteral("id")).toString();
    }
    require(!duplicateId.isEmpty()
        && controller.updateBibleItemDetail(duplicateId, QStringLiteral("sourceLanguage"), QStringLiteral("中文")),
        controller.errorMessage());
    require(!controller.updateBibleItemDetail(duplicateId, QStringLiteral("targetLanguage"), QStringLiteral("English")),
        QStringLiteral("应用层接受了同一原文和语言方向的重复词条"));
    save(controller);
    const QString path = controller.currentProjectPath();
    require(controller.closeProject() && controller.openProject(path), controller.errorMessage());
    require(controller.bibleItems().size() == 3, QStringLiteral("重开后未保留多语言词条或重复方向保护"));
    require(controller.closeProject(), controller.errorMessage());
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName(QStringLiteral("SceneForgeTests"));
    QCoreApplication::setApplicationName(QStringLiteral("QualityReviewTests"));
    try {
        verifySoundFindingUsesAvailableAudio();
        verifyWorkflowAndPackages();
        verifySequenceFindingReviewIsRevisionScoped();
        verifySequenceReviewWorkspacePersistenceAndPackages();
        verifySequenceReviewWorkspaceSchemaMigration();
        verifyLocalizationIdentityByLanguageDirection();
        verifyMigrationAndFailure();
        std::cout << "Quality review persistence, migration and stale confirmation checks passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
