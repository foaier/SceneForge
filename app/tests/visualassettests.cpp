#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/projectlifecycleservice.h"
#include "../src/project/projectpackageinspection.h"
#include "../src/project/projectpackagerestorepreview.h"
#include "../src/project/projectrepository.h"
#include "../src/project/visualasset.h"
#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <algorithm>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool value, const QString& message, const std::source_location location = std::source_location::current())
{ if (!value) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString()); }
void save(ProjectController& c)
{
    c.retrySave(); QEventLoop loop;
    QObject::connect(&c, &ProjectController::saveStatusChanged, &loop, [&] { if (c.saveStatus() == "saved" || c.saveStatus() == "failed") loop.quit(); });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit); loop.exec(); require(c.saveStatus() == "saved", c.errorMessage());
}
QVariantList assets(ProjectController& c, const QString& id) { return c.visualReferenceSnapshot(id).value("reference").toMap().value("assets").toList(); }
void verify()
{
    QTemporaryDir temporary;
    const auto source = temporary.filePath(QStringLiteral("原图.png"));
    QImage image(40, 20, QImage::Format_RGB32); image.fill(Qt::darkBlue);
    require(image.save(source), "image");
    const auto wrong = temporary.filePath("wrong.png"); image.fill(Qt::red); require(image.save(wrong), "image");
    ProjectController c;
    require(c.setLibraryRoot(temporary.filePath("library")) && c.createProject(QStringLiteral("图片验证"), {}) && c.createScene(), c.errorMessage());
    const auto scene = c.scenes().first().toMap().value("id").toString();
    require(c.createVisualReference(scene), c.errorMessage());
    const auto ref = c.visualReferences().first().toMap().value("id").toString();
    require(c.createShot(scene), c.errorMessage());
    const auto shot = c.shots().first().toMap().value("id").toString();
    const auto block = c.scriptBlocks().first().toMap().value("id").toString();
    require(c.setScriptBlockScene(block, scene) && c.setShotScriptBlock(shot, block, true)
        && c.setVisualReferenceShot(ref, shot, true), c.errorMessage());
    save(c);
    auto baseline = c.visualReferenceSnapshot(ref);
    const auto invalidImage = temporary.filePath("not-image.png");
    QFile invalidFile(invalidImage);
    require(invalidFile.open(QIODevice::WriteOnly) && invalidFile.write("not an image") == 12, "invalid fixture"); invalidFile.close();
    require(!c.importVisualImage(baseline, QUrl::fromLocalFile(invalidImage), {}) && assets(c, ref).isEmpty(), QStringLiteral("无效图片仍加入参考"));
    require(invalidFile.open(QIODevice::WriteOnly) && invalidFile.resize(32 * 1024 * 1024 + 1), "bounded oversized fixture"); invalidFile.close();
    require(!c.importVisualImage(baseline, QUrl::fromLocalFile(invalidImage), {}) && assets(c, ref).isEmpty(), QStringLiteral("超限图片仍加入参考"));
    require(!c.importVisualImage(baseline, QUrl::fromLocalFile(source), {{"rightsStatus", "licensed"}}), QStringLiteral("授权依据缺失未提示"));
    require(c.importVisualImage(baseline, QUrl::fromLocalFile(source), {}), c.errorMessage());
    require(assets(c, ref).size() == 1, QStringLiteral("图片记录丢失"));
    const auto asset = assets(c, ref).first().toMap();
    const auto id = asset.value("id").toString();
    const auto path = c.currentProjectPath();
    {
        QFile sidecar(temporary.filePath(QStringLiteral("原图.sceneforge.json")));
        require(sidecar.open(QIODevice::WriteOnly) && sidecar.write("{}") == 2, "sidecar fixture"); sidecar.close();
        const QDir stored(QDir(path).filePath("media/originals/visual-assets"));
        const auto filesBefore = stored.entryList(QDir::Files);
        require(!c.importVisualImage(c.visualReferenceSnapshot(ref), QUrl::fromLocalFile(source), {}), "mismatched sidecar imported");
        require(stored.entryList(QDir::Files) == filesBefore && assets(c, ref).size() == 1, "failed derivative import left a file or record");
        auto restoring = asset; QString error;
        require(!storeVisualImage(path, source, &restoring, &error) && !visualAssetFile(path, asset).isEmpty(), "failed sidecar removed existing original");
        require(sidecar.remove(), "remove fixture sidecar");
    }
    require(!c.visualImageUrl(ref, id).isEmpty() && asset.value("status") == "candidate" && asset.value("rightsStatus") == "unknown", QStringLiteral("来源或默认状态错误"));
    require(!c.updateVisualImage(baseline, id, {{"status", "accepted"}}), QStringLiteral("旧图片窗口写入"));
    baseline = c.visualReferenceSnapshot(ref);
    require(c.updateVisualImage(baseline, id, {{"status", "accepted"}, {"rightsStatus", "licensed"}, {"rightsNote", QStringLiteral("作者授权用于此短片")}}), c.errorMessage());
    {
        auto failure = QSqlDatabase::addDatabase("QSQLITE", "visual-save-failure");
        failure.setDatabaseName(QDir(path).filePath("project.sqlite")); require(failure.open(), "failure db");
        QSqlQuery query(failure);
        require(query.exec("CREATE TRIGGER reject_asset_update BEFORE UPDATE ON visual_references BEGIN SELECT RAISE(ABORT,'injected'); END"), "trigger");
        require(!c.updateVisualImage(c.visualReferenceSnapshot(ref), id, {{"source", QStringLiteral("保存失败后保留的来源")}})
            && c.saveStatus() == "failed" && assets(c, ref)[0].toMap().value("source") == QStringLiteral("保存失败后保留的来源"), QStringLiteral("图片保存失败未保留草稿或错误报告成功"));
        require(query.exec("DROP TRIGGER reject_asset_update"), "drop trigger");
        failure.close();
    }
    QSqlDatabase::removeDatabase("visual-save-failure");
    save(c);
    require(c.updateScriptBlock(block, "action", QStringLiteral("已修改上游剧本")), c.errorMessage()); save(c);
    bool locatedImage = false;
    for (const auto& value : c.storyImpacts()) if (value.toMap().value("visualReferenceId") == ref && value.toMap().value("reviewStatus") == "open") locatedImage = true;
    require(locatedImage && assets(c, ref).first().toMap().value("status") == "accepted" && !c.visualImageUrl(ref, id).isEmpty(), QStringLiteral("剧本变化未提示图片复核或改写了图片"));
    require(c.duplicateScene(scene), c.errorMessage()); save(c);
    require(c.visualReferences().size() == 2 && assets(c, ref).size() == 1, QStringLiteral("场次复制丢失图片"));
    ProjectInfo info; info.id = c.currentProjectId(); info.path = path; info.name = c.currentProjectName(); info.projectType = c.currentProjectType();
    QString error;
    const auto package = temporary.filePath("full.sfpackage");
    require(ProjectPackageService::createPackage(info, package, true, &error), error);
    QFile manifest(QDir(package).filePath("manifest.json")); require(manifest.open(QIODevice::ReadOnly), "manifest");
    auto object = QJsonDocument::fromJson(manifest.readAll()).object(); manifest.close();
    require(object.value("visualSources").toArray().size() == 2
        && object.value("visualSources").toArray()[0].toObject().value("rightsNote") == QStringLiteral("作者授权用于此短片"), QStringLiteral("清单没有授权来源"));
    const auto restoreLibrary = temporary.filePath("restored"); require(QDir().mkpath(restoreLibrary), "mkdir");
    ProjectInfo restored;
    require(ProjectPackageService::restorePackage(package, restoreLibrary, &restored, &error), error);
    require(c.closeProject() && c.setLibraryRoot(restoreLibrary) && c.openProject(restored.path), c.errorMessage());
    require(!c.visualImageUrl(ref, id).isEmpty() && assets(c, ref)[0].toMap().value("status") == "accepted", QStringLiteral("恢复图片或选择状态错误"));
    require(QFile::remove(c.visualImageUrl(ref, id).toLocalFile()), "remove fixture");
    require(c.visualImageUrl(ref, id).isEmpty(), QStringLiteral("缺图仍返回可用"));
    const auto missing = inspectProjectPackage(restored, {}, &error);
    require(!missing.isEmpty() && missing.value("warnings").toStringList().join('\n').contains(QStringLiteral("图片未随包")), error);
    const auto missingPackage = temporary.filePath("missing.sfpackage");
    require(ProjectPackageService::createPackage(restored, missingPackage, true, &error), error);
    const auto restorePreview = inspectPackageRestore(QFileInfo(missingPackage).canonicalFilePath(), QFileInfo(restoreLibrary).canonicalFilePath(), "missing image", &error);
    require(!restorePreview.isEmpty() && restorePreview.value("warnings").toStringList().join('\n').contains(QStringLiteral("参考图片未随包")), error);
    ProjectInfo missingRestored;
    QString notice;
    require(ProjectPackageService::restorePackage(missingPackage, restoreLibrary, &missingRestored, &error, {}, &notice)
        && notice.contains(QStringLiteral("参考图片缺失")), error);
    baseline = c.visualReferenceSnapshot(ref);
    require(!c.recoverVisualImage(baseline, id, QUrl::fromLocalFile(wrong)) && c.visualImageUrl(ref, id).isEmpty(), QStringLiteral("不同原图被补入"));
    require(c.recoverVisualImage(baseline, id, QUrl::fromLocalFile(source)) && !c.visualImageUrl(ref, id).isEmpty(), c.errorMessage());
    ProjectPackageContents selected; selected.visualReferences = false;
    const auto partial = temporary.filePath("partial.sfpackage");
    require(ProjectPackageService::createPackage(restored, partial, selected, &error), error);
    require(!QFileInfo::exists(QDir(partial).filePath(asset.value("path").toString())), QStringLiteral("排除视觉参考仍打包图片"));
    {
        auto check = QSqlDatabase::addDatabase("QSQLITE", "excluded-image-history");
        check.setDatabaseName(QDir(partial).filePath("project.sqlite")); require(check.open(), "partial history db");
        QSqlQuery query(check);
        require(query.exec("SELECT COUNT(*) FROM content_history WHERE scope_type='episode' AND json_extract(snapshot_json,'$.visualReferences') IS NOT NULL")
            && query.next() && query.value(0).toInt() == 0, QStringLiteral("排除参考后历史仍泄漏图片来源"));
        query.finish(); check.close();
    }
    QSqlDatabase::removeDatabase("excluded-image-history");
    require(c.removeVisualImage(c.visualReferenceSnapshot(ref), id), c.errorMessage());
    require(assets(c, ref).isEmpty(), QStringLiteral("移除记录失败"));
    const auto other = c.visualReferences().last().toMap().value("id").toString();
    require(!c.visualImageUrl(other, id).isEmpty(), QStringLiteral("移除误删其他参考图片"));
    const auto restoredPath = c.currentProjectPath(); require(c.closeProject(), c.errorMessage());
    require(c.openProject(restoredPath) && !c.visualImageUrl(other, id).isEmpty(), c.errorMessage());
    require(c.closeProject(), c.errorMessage());
    // 老作品升级保存旧条目，且升级前数据库备份确实是 v18。
    ProjectInfo copy;
    const auto sourceLibrary = temporary.filePath("library");
    require(ProjectLifecycleService::duplicateProject(sourceLibrary, path, &copy, &error), error);
    require(copy.id != info.id && c.setLibraryRoot(sourceLibrary) && c.openProject(copy.path)
        && !c.visualImageUrl(ref, id).isEmpty(), QStringLiteral("作品副本没有独立身份或图片不可用"));
    require(c.closeProject(), c.errorMessage());
    auto db = QSqlDatabase::addDatabase("QSQLITE", "asset-migration");
    db.setDatabaseName(QDir(path).filePath("project.sqlite")); require(db.open(), "db");
    QSqlQuery q(db); require(q.exec(QStringLiteral("DROP TABLE IF EXISTS voice_authorizations")) && q.exec("DROP TABLE IF EXISTS sound_cues") && q.exec("DROP TABLE IF EXISTS dialogue_lines")
        && q.exec("DROP TABLE IF EXISTS voice_profiles")
        && q.exec("DROP TABLE shot_media_assets") && q.exec("DROP TABLE media_assets")
        && q.exec("ALTER TABLE shots DROP COLUMN design_candidates_json")
        && q.exec("ALTER TABLE visual_references DROP COLUMN assets_json")
        && q.exec("ALTER TABLE shots DROP COLUMN workflow_status") && q.exec("DROP TABLE IF EXISTS edit_sequence_history") && q.exec("DROP TABLE IF EXISTS edit_sequence_versions") && q.exec("DROP TABLE IF EXISTS subtitle_tracks") && q.exec(QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")) && q.exec("PRAGMA user_version=18"), "downgrade");
    db.close();
    require(c.setLibraryRoot(temporary.filePath("library")) && c.openProject(path), c.errorMessage());
    require(c.visualReferences().size() == 2 && assets(c, ref).isEmpty(), QStringLiteral("旧条目迁移错误"));
    require(QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-19-*.sqlite"}, QDir::Files).size() == 1
        && QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-20-*.sqlite"}, QDir::Files).size() == 1
        && QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-21-*.sqlite"}, QDir::Files).size() == 1
        && QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-22-*.sqlite"}, QDir::Files).size() == 1,
        QStringLiteral("迁移备份缺失"));
    require(c.closeProject(), c.errorMessage());
    require(db.open() && q.exec("DROP TABLE IF EXISTS edit_sequence_history") && q.exec("DROP TABLE IF EXISTS edit_sequence_versions") && q.exec("DROP TABLE IF EXISTS subtitle_tracks") && q.exec(QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")) && q.exec("PRAGMA user_version=18"), "prepare migration conflict");
    db.close();
    require(!c.openProject(path), QStringLiteral("迁移列冲突仍打开作品"));
    require(db.open() && q.exec("PRAGMA user_version") && q.next() && q.value(0).toInt() == 18,
        QStringLiteral("迁移失败仍提升版本"));
    q.finish();
    require(q.exec(QStringLiteral("DROP TABLE IF EXISTS voice_authorizations")) && q.exec("DROP TABLE IF EXISTS sound_cues") && q.exec("DROP TABLE IF EXISTS dialogue_lines")
        && q.exec("DROP TABLE IF EXISTS voice_profiles")
        && q.exec("DROP TABLE shot_media_assets") && q.exec("DROP TABLE media_assets")
        && q.exec("ALTER TABLE shots DROP COLUMN design_candidates_json")
        && q.exec("ALTER TABLE visual_references DROP COLUMN assets_json")
        && q.exec("ALTER TABLE shots DROP COLUMN workflow_status"), "repair migration fixture");
    db.close();
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
}

void verifyReferenceSplitIsolation()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建独立参考测试目录。"));
    const auto imagePath = temporary.filePath(QStringLiteral("候选.png"));
    QImage image(32, 24, QImage::Format_RGB32);
    image.fill(Qt::darkGreen);
    require(image.save(imagePath), QStringLiteral("无法创建参考图片测试文件。"));

    ProjectController controller;
    require(controller.setLibraryRoot(temporary.filePath(QStringLiteral("作品库")))
        && controller.createProject(QStringLiteral("镜头专用参考"), {})
        && controller.createScene(), controller.errorMessage());
    const QString sceneId = controller.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId) && controller.createShot(sceneId)
        && controller.createVisualReference(sceneId), controller.errorMessage());
    const auto shots = controller.shots();
    const QString firstShotId = shots.at(0).toMap().value(QStringLiteral("id")).toString();
    const QString secondShotId = shots.at(1).toMap().value(QStringLiteral("id")).toString();
    const QString originalReferenceId = controller.visualReferences().first().toMap()
                                            .value(QStringLiteral("id")).toString();
    require(controller.setVisualReferenceShot(originalReferenceId, firstShotId, true)
        && controller.setVisualReferenceShot(originalReferenceId, secondShotId, true)
        && controller.importVisualImage(controller.visualReferenceSnapshot(originalReferenceId),
                                        QUrl::fromLocalFile(imagePath), {}),
        controller.errorMessage());
    const QVariantMap originalImage = assets(controller, originalReferenceId).first().toMap();
    require(controller.adoptVisualImage(controller.visualReferenceSnapshot(originalReferenceId),
                                        originalImage.value(QStringLiteral("id")).toString()),
            controller.errorMessage());
    require(controller.splitVisualReferenceForShot(originalReferenceId, secondShotId),
            controller.errorMessage());

    QString independentReferenceId;
    for (const QVariant& value : controller.visualReferences()) {
        const QVariantMap reference = value.toMap();
        if (reference.value(QStringLiteral("id")).toString() != originalReferenceId)
            independentReferenceId = reference.value(QStringLiteral("id")).toString();
    }
    require(!independentReferenceId.isEmpty()
        && controller.visualReferenceSnapshot(originalReferenceId).value(QStringLiteral("reference")).toMap()
               .value(QStringLiteral("shotIds")).toStringList() == QStringList{firstShotId}
        && controller.visualReferenceSnapshot(independentReferenceId).value(QStringLiteral("reference")).toMap()
               .value(QStringLiteral("shotIds")).toStringList() == QStringList{secondShotId}
        && assets(controller, originalReferenceId).first().toMap().value(QStringLiteral("status"))
               == QStringLiteral("accepted")
        && assets(controller, independentReferenceId).first().toMap().value(QStringLiteral("status"))
               == QStringLiteral("accepted"),
        QStringLiteral("拆分没有隔离镜头关系或复制初始采用图状态。"));

    require(controller.importVisualImage(controller.visualReferenceSnapshot(independentReferenceId),
                                         QUrl::fromLocalFile(imagePath), {}),
            controller.errorMessage());
    const QVariantList independentAssets = assets(controller, independentReferenceId);
    const QString newAssetId = independentAssets.last().toMap().value(QStringLiteral("id")).toString();
    require(controller.adoptVisualImage(controller.visualReferenceSnapshot(independentReferenceId), newAssetId),
            controller.errorMessage());
    require(assets(controller, originalReferenceId).size() == 1
        && assets(controller, originalReferenceId).first().toMap().value(QStringLiteral("status"))
               == QStringLiteral("accepted")
        && assets(controller, independentReferenceId).first().toMap().value(QStringLiteral("status"))
               == QStringLiteral("archived")
        && assets(controller, independentReferenceId).last().toMap().value(QStringLiteral("status"))
               == QStringLiteral("accepted"),
        QStringLiteral("独立参考中的候选采用影响了共享参考的图片选择状态。"));

    const QString projectPath = controller.currentProjectPath();
    save(controller);
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    require(controller.visualReferences().size() == 2
        && controller.visualReferenceSnapshot(independentReferenceId).value(QStringLiteral("reference")).toMap()
               .value(QStringLiteral("shotIds")).toStringList() == QStringList{secondShotId}
        && assets(controller, originalReferenceId).first().toMap().value(QStringLiteral("status"))
               == QStringLiteral("accepted")
        && assets(controller, independentReferenceId).last().toMap().value(QStringLiteral("status"))
               == QStringLiteral("accepted"),
        QStringLiteral("拆分关系或独立选择状态在保存重开后丢失。"));

    ProjectInfo source;
    source.id = controller.currentProjectId();
    source.name = controller.currentProjectName();
    source.path = projectPath;
    source.projectType = controller.currentProjectType();
    QString error;
    const QString packagePath = temporary.filePath(QStringLiteral("镜头专用参考.sfpackage"));
    require(ProjectPackageService::createPackage(source, packagePath, true, &error), error);
    const QString restoreLibrary = temporary.filePath(QStringLiteral("恢复作品库"));
    require(QDir().mkpath(restoreLibrary), QStringLiteral("无法创建资料包恢复目录。"));
    ProjectInfo restored;
    require(ProjectPackageService::restorePackage(packagePath, restoreLibrary, &restored, &error), error);
    ProjectRepository repository;
    require(repository.setLibraryRoot(restoreLibrary, &error)
        && repository.openProject(restored.path, nullptr, &error), error);
    ProjectDraft restoredDraft;
    require(repository.loadDraft(&restoredDraft, &error), error);
    const auto restoredReference = std::find_if(restoredDraft.episodes.first().visualReferences.cbegin(),
        restoredDraft.episodes.first().visualReferences.cend(),
        [&independentReferenceId](const VisualReferenceDraft& value) {
            return value.id == independentReferenceId;
        });
    require(restoredReference != restoredDraft.episodes.first().visualReferences.cend()
        && restoredReference->shotIds == QStringList{secondShotId}
        && restoredReference->assets.size() == 2
        && restoredDraft.episodes.first().visualReferences.first().assets.first().toMap()
               .value(QStringLiteral("status")) == QStringLiteral("accepted")
        && restoredReference->assets.last().toMap().value(QStringLiteral("status"))
               == QStringLiteral("accepted"),
        QStringLiteral("资料包往返没有保留拆分关系和独立候选状态。"));
    repository.closeProject();
    require(controller.closeProject(), controller.errorMessage());
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("VisualAssetTests");
    try { verify(); verifyReferenceSplitIsolation(); std::cout << "Visual sources, selection, copying, packages, recovery, migration and per-shot replacement isolation passed.\n"; return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
