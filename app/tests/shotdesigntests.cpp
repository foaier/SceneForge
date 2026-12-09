#include "../src/project/projectcontroller.h"
#include "../src/project/storystructureedit.h"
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
        {"emotion", QStringLiteral("迟疑")}, {"soundNotes", QStringLiteral("钟声渐弱")},
        {"visualToneDeviation", QStringLiteral("intentional")},
        {"visualToneDeviationReason", QStringLiteral("主角此刻进入失真记忆，故意采用过曝暖色。")},
        {"durationSeconds", 3.5}};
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
    auto unexplainedDeviation = design;
    unexplainedDeviation.insert(QStringLiteral("visualToneDeviationReason"), QString());
    require(!controller.updateShotDesign(projectId, episodeId, baseline, description, unexplainedDeviation)
                && snapshot() == baseline,
            QStringLiteral("缺少理由的视觉基调偏离被保存，或部分改写镜头。"));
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
    const auto workflowBaseline = QJsonObject::fromVariantMap(snapshot()).toVariantMap();
    const auto preservedDescription = snapshot().value("description");
    const auto preservedContentStatus = snapshot().value("contentStatus");
    require(controller.setShotWorkflowStatus(projectId, episodeId, workflowBaseline, QStringLiteral("to_generate")),
        controller.errorMessage());
    require(snapshot().value("workflowStatus") == QStringLiteral("to_generate")
        && snapshot().value("contentStatus") == preservedContentStatus
        && snapshot().value("description") == preservedDescription, QStringLiteral("制作进度修改了正文确认或镜头内容"));
    const auto generatedBaseline = QJsonObject::fromVariantMap(snapshot()).toVariantMap();
    require(!controller.setShotWorkflowStatus(projectId, episodeId, generatedBaseline, QStringLiteral("invented"))
        && snapshot().value("workflowStatus") == QStringLiteral("to_generate"), QStringLiteral("接受无效制作进度"));
    require(!controller.setShotWorkflowStatus(projectId, episodeId, workflowBaseline, QStringLiteral("redo")),
        QStringLiteral("过期制作进度窗口覆盖了最新状态"));
    for (const auto& status : {QStringLiteral("to_design"), QStringLiteral("to_generate"), QStringLiteral("to_review"),
                               QStringLiteral("confirmed"), QStringLiteral("redo"), QStringLiteral("archived")}) {
        const auto current = QJsonObject::fromVariantMap(snapshot()).toVariantMap();
        require(controller.setShotWorkflowStatus(projectId, episodeId, current, status), controller.errorMessage());
        require(snapshot().value("workflowStatus") == status, QStringLiteral("未保存制作进度：") + status);
    }
    save(controller);
    const auto expected = controller.shots();
    require(controller.closeProject() && controller.openProject(projectPath) && controller.shots() == expected
        && find(controller.shots(), shotId).value("workflowStatus") == QStringLiteral("archived"), controller.errorMessage());
    const auto shotsBeforeCopy = controller.shots();
    const auto structure = controller.storyStructureSnapshot();
    const auto copyPreview = controller.previewStoryStructure(structure, QStringLiteral("copy_shot"), shotId, {});
    require(!copyPreview.isEmpty() && controller.applyStoryStructure(structure, QStringLiteral("copy_shot"), shotId, {}),
        controller.errorMessage());
    int copiedShotCount = 0;
    QString copiedShotId;
    for (const auto& value : controller.shots()) {
        const auto shot = value.toMap();
        const bool existed = std::any_of(shotsBeforeCopy.cbegin(), shotsBeforeCopy.cend(), [&](const auto& old) {
            return old.toMap().value("id") == shot.value("id");
        });
        if (!existed) {
            ++copiedShotCount;
            copiedShotId = shot.value("id").toString();
            require(shot.value("workflowStatus") == QStringLiteral("to_design"), QStringLiteral("复制镜头没有重置为待设计"));
        }
    }
    require(copiedShotCount == 1, QStringLiteral("复制镜头数量错误"));
    const auto originalShotCount = controller.shots().size();
    require(controller.duplicateScene(sceneId), controller.errorMessage());
    int designedShots = 0;
    for (const auto& value : controller.shots()) if (value.toMap().value("design").toMap() == design) ++designedShots;
    require(designedShots == 4 && controller.shots().size() == originalShotCount + 3,
        QStringLiteral("复制场次丢失镜头设计"));
    for (qsizetype i = originalShotCount; i < controller.shots().size(); ++i)
        require(controller.shots()[i].toMap().value("workflowStatus") == QStringLiteral("to_design"),
            QStringLiteral("复制场次未重置镜头制作进度"));
    auto candidateBaseline = find(controller.shots(), copiedShotId);
    auto alternativeDesign = design;
    alternativeDesign.insert(QStringLiteral("subject"), QStringLiteral("镜中倒影与旧钟"));
    const QString alternativeDescription = QStringLiteral("她从镜中发现钟面反射出另一个房间。" );
    require(!controller.saveShotDesignCandidate(projectId, episodeId, candidateBaseline,
                QStringLiteral("  "), alternativeDescription, alternativeDesign)
        && find(controller.shots(), copiedShotId).value("designCandidates").toList().isEmpty(),
        QStringLiteral("空名称候选被保存"));
    require(controller.saveShotDesignCandidate(projectId, episodeId, candidateBaseline,
                QStringLiteral("镜中线索"), alternativeDescription, alternativeDesign),
        controller.errorMessage());
    require(!controller.setShotDesignCandidateRejected(projectId, episodeId, candidateBaseline,
                {}, true), QStringLiteral("接受候选后未拒绝过期编辑快照"));
    auto candidateShot = find(controller.shots(), copiedShotId);
    auto candidates = candidateShot.value("designCandidates").toList();
    require(candidates.size() == 1, QStringLiteral("候选没有写入镜头"));
    const QString firstCandidateId = candidates.first().toMap().value("id").toString();
    candidateBaseline = candidateShot;
    require(controller.setShotDesignCandidateRejected(projectId, episodeId, candidateBaseline,
                firstCandidateId, true), controller.errorMessage());
    require(find(controller.shots(), copiedShotId).value("design").toMap() == design,
        QStringLiteral("拒绝候选改写了正式镜头"));
    candidateBaseline = find(controller.shots(), copiedShotId);
    require(!controller.adoptShotDesignCandidate(projectId, episodeId, candidateBaseline, firstCandidateId),
        QStringLiteral("被拒绝的候选仍可直接采用"));
    require(controller.setShotDesignCandidateRejected(projectId, episodeId, candidateBaseline,
                firstCandidateId, false), controller.errorMessage());
    candidateBaseline = find(controller.shots(), copiedShotId);
    require(controller.adoptShotDesignCandidate(projectId, episodeId, candidateBaseline, firstCandidateId),
        controller.errorMessage());
    candidateShot = find(controller.shots(), copiedShotId);
    require(candidateShot.value("design").toMap() == alternativeDesign
        && candidateShot.value("description") == alternativeDescription
        && candidateShot.value("designCandidates").toList().first().toMap().value("status") == QStringLiteral("accepted"),
        QStringLiteral("采用候选未更新正式设计或状态"));
    auto secondAlternative = alternativeDesign;
    secondAlternative.insert(QStringLiteral("cameraMovement"), QStringLiteral("快速横移"));
    candidateBaseline = candidateShot;
    require(controller.saveShotDesignCandidate(projectId, episodeId, candidateBaseline,
                QStringLiteral("快速横移方案"), QStringLiteral("镜头横向掠过钟面。"), secondAlternative),
        controller.errorMessage());
    candidateBaseline = find(controller.shots(), copiedShotId);
    const auto secondCandidateId = candidateBaseline.value("designCandidates").toList().last().toMap()
                                      .value("id").toString();
    require(controller.adoptShotDesignCandidate(projectId, episodeId, candidateBaseline, secondCandidateId),
        controller.errorMessage());
    candidateShot = find(controller.shots(), copiedShotId);
    candidates = candidateShot.value("designCandidates").toList();
    require(candidateShot.value("design").toMap() == secondAlternative
        && candidates[0].toMap().value("status") == QStringLiteral("candidate")
        && candidates[1].toMap().value("status") == QStringLiteral("accepted"),
        QStringLiteral("替换采用候选后旧采用状态未回退"));
    const auto persistedCandidates = candidateShot.value("designCandidates");
    const int copiedShotIndex = candidateShot.value("sortOrder").toInt();
    save(controller);
    require(controller.closeProject() && controller.openProject(projectPath)
        && find(controller.shots(), copiedShotId).value("designCandidates") == persistedCandidates,
        QStringLiteral("候选保存后重开丢失"));
    const QVariantMap savedRouteBaseline = controller.storyboardVersionBaseline();
    require(controller.createStoryboardVersion(savedRouteBaseline, QStringLiteral("悬疑路线 A")),
        controller.errorMessage());
    require(controller.storyboardVersions().size() == 1
        && controller.storyboardVersions().first().toMap().value("summary") == QStringLiteral("悬疑路线 A"),
        QStringLiteral("分镜路线版本未保存或未显示"));
    const QString originalRouteDescription = find(controller.shots(), copiedShotId)
                                                 .value("description").toString();
    require(controller.updateShot(copiedShotId, QStringLiteral("修改后的镜头"),
                                  QStringLiteral("切换到另一个房间。"))
        && controller.createShot(sceneId), controller.errorMessage());
    const auto changedRouteBaseline = controller.storyboardVersionBaseline();
    const QString routeVersionId = controller.storyboardVersions().first().toMap().value("id").toString();
    auto routePreview = controller.previewStoryboardVersion(changedRouteBaseline, routeVersionId);
    require(routePreview.value("canRestore").toBool()
        && routePreview.value("changedCount").toInt() >= 1
        && routePreview.value("removedCount").toInt() == 1,
        QStringLiteral("分镜路线恢复差异未正确预览"));
    auto staleRouteBaseline = changedRouteBaseline;
    require(controller.updateShot(copiedShotId, QStringLiteral("预览后改动"),
                                  QStringLiteral("预览后的镜头内容。")), controller.errorMessage());
    routePreview = controller.previewStoryboardVersion(staleRouteBaseline, routeVersionId);
    require(routePreview.value("stale").toBool() && !routePreview.value("canRestore").toBool()
        && !controller.restoreStoryboardVersion(staleRouteBaseline, routeVersionId),
        QStringLiteral("过期分镜恢复预览仍可提交"));
    const auto latestRouteBaseline = controller.storyboardVersionBaseline();
    routePreview = controller.previewStoryboardVersion(latestRouteBaseline, routeVersionId);
    require(routePreview.value("canRestore").toBool()
        && controller.restoreStoryboardVersion(latestRouteBaseline, routeVersionId),
        controller.errorMessage());
    require(controller.shots().size() == savedRouteBaseline.value("shots").toList().size()
        && find(controller.shots(), copiedShotId).value("description") == originalRouteDescription,
        QStringLiteral("分镜路线恢复未回到保存内容"));
    require(controller.storyboardVersions().size() == 2,
        QStringLiteral("路线恢复前没有自动保留当前路线"));
    const auto originalCandidateIds = [&] {
        QStringList ids;
        for (const auto& value : persistedCandidates.toList()) ids.append(value.toMap().value("id").toString());
        return ids;
    }();
    const auto sourceEpisodeShots = controller.shots();
    require(controller.duplicateEpisode(episodeId), controller.errorMessage());
    const auto duplicatedEpisodeShots = controller.shots();
    require(duplicatedEpisodeShots.size() == sourceEpisodeShots.size()
        && controller.currentEpisodeId() != episodeId, QStringLiteral("复制剧集改变镜头数量"));
    for (qsizetype i = 0; i < sourceEpisodeShots.size(); ++i)
        require(duplicatedEpisodeShots[i].toMap().value("design")
                    == sourceEpisodeShots[i].toMap().value("design"),
            QStringLiteral("复制剧集丢失镜头设计"));
    const auto duplicatedShot = duplicatedEpisodeShots.at(copiedShotIndex).toMap();
    require(duplicatedShot.value("id").toString() != copiedShotId,
        QStringLiteral("复制剧集复用了镜头身份"));
    const auto duplicatedCandidates = duplicatedShot.value("designCandidates").toList();
    require(duplicatedCandidates.size() == originalCandidateIds.size(), QStringLiteral("复制剧集丢失候选"));
    for (qsizetype i = 0; i < duplicatedCandidates.size(); ++i)
        require(!originalCandidateIds.contains(duplicatedCandidates[i].toMap().value("id").toString())
            && duplicatedCandidates[i].toMap().value("status") == QStringLiteral("candidate"),
            QStringLiteral("复制剧集复用了候选身份或保留旧采用状态"));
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
        const auto routeHistory = reader.loadHistory(QStringLiteral("storyboard_version"),
                                                     sourceDraft.episodes[0].id, &error);
        require(error.isEmpty(), error);
        require(includeShots ? draft.episodes[0].shots[1].design == sourceDraft.episodes[0].shots[1].design
            : draft.episodes[0].shots.isEmpty(), QStringLiteral("打包恢复未遵循分镜范围或丢失设计字段"));
        if (includeShots) {
            const auto packagedCandidateShot = std::find_if(draft.episodes[0].shots.cbegin(),
                draft.episodes[0].shots.cend(), [&](const ShotDraft& shot) { return shot.id == copiedShotId; });
            require(packagedCandidateShot != draft.episodes[0].shots.cend()
                && packagedCandidateShot->designCandidates.size() == 2
                && routeHistory.size() == 2, QStringLiteral("完整资料包丢失镜头候选或路线版本"));
        } else {
            require(routeHistory.isEmpty(), QStringLiteral("排除分镜的资料包泄露路线版本"));
        }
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
        require(query.exec(QStringLiteral("DROP TABLE IF EXISTS voice_authorizations")) && query.exec(QStringLiteral("DROP TABLE IF EXISTS sound_cues")) && query.exec(QStringLiteral("DROP TABLE IF EXISTS dialogue_lines"))
            && query.exec(QStringLiteral("DROP TABLE IF EXISTS voice_profiles"))
            && query.exec(QStringLiteral("DROP TABLE shot_media_assets"))
            && query.exec(QStringLiteral("DROP TABLE media_assets"))
            && query.exec(QStringLiteral("ALTER TABLE shots DROP COLUMN design_json"))
            && query.exec(QStringLiteral("ALTER TABLE shots DROP COLUMN design_candidates_json"))
            && query.exec(QStringLiteral("ALTER TABLE visual_references DROP COLUMN assets_json"))
            && query.exec(QStringLiteral("ALTER TABLE shots DROP COLUMN workflow_status"))
            && query.exec(QStringLiteral("DROP TABLE scene_bible_items"))
            && query.exec(QStringLiteral("ALTER TABLE scenes DROP COLUMN breakdown_json"))
            && query.exec("DROP TABLE IF EXISTS edit_sequence_history") && query.exec("DROP TABLE IF EXISTS edit_sequence_versions") && query.exec("DROP TABLE IF EXISTS subtitle_tracks") && query.exec(QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")) && query.exec(QStringLiteral("PRAGMA user_version=14")), query.lastError().text());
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
        require(query.exec(QStringLiteral("PRAGMA user_version")) && query.next() && query.value(0).toInt() == 64,
            QStringLiteral("未升级到当前 v22"));
        require(query.exec(QStringLiteral("SELECT workflow_status FROM shots")) && query.next()
            && query.value(0).toString() == QStringLiteral("to_design"), QStringLiteral("旧镜头进度迁移默认值错误"));
        require(query.exec(QStringLiteral("SELECT design_candidates_json FROM shots")) && query.next()
            && query.value(0).toString() == QStringLiteral("[]"), QStringLiteral("旧镜头候选迁移默认值错误"));
        require(query.exec(QStringLiteral("UPDATE shots SET design_json='[]'")), query.lastError().text());
    });
    const auto corruptBytes = beforeBadData();
    require(!controller.openProject(path) && !controller.hasOpenProject()
        && beforeBadData() == corruptBytes, QStringLiteral("损坏设计被忽略或静默清空"));
    withDatabase(path, [](QSqlDatabase& db) {
        QSqlQuery query(db);
        require(query.exec(QStringLiteral("UPDATE shots SET design_json='{}'"))
            && query.exec("DROP TABLE IF EXISTS edit_sequence_history") && query.exec("DROP TABLE IF EXISTS edit_sequence_versions") && query.exec("DROP TABLE IF EXISTS subtitle_tracks") && query.exec(QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")) && query.exec(QStringLiteral("PRAGMA user_version=14")), query.lastError().text());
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
