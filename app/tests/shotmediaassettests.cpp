#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/projectrepository.h"

#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QJsonObject>
#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>

#include <algorithm>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;

namespace {

void require(bool condition, const QString& message)
{
    if (!condition) {
        throw std::runtime_error(message.toStdString());
    }
}

void save(ProjectController& controller)
{
    controller.retrySave();
    QElapsedTimer timer;
    timer.start();
    while (controller.saveStatus() != QStringLiteral("saved") && timer.elapsed() < 10000) {
        QEventLoop loop;
        QTimer::singleShot(5, &loop, &QEventLoop::quit);
        loop.exec();
    }
    require(controller.saveStatus() == QStringLiteral("saved"), controller.errorMessage());
}

QVariantMap findById(const QVariantList& values, const QString& id)
{
    for (const QVariant& value : values) {
        const QVariantMap item = value.toMap();
        if (item.value(QStringLiteral("id")).toString() == id) {
            return item;
        }
    }
    return {};
}

QString linkedAssetId(const QVariantMap& shot)
{
    const QVariantList links = shot.value(QStringLiteral("mediaAssets")).toList();
    return links.isEmpty() ? QString() : links.first().toMap().value(QStringLiteral("assetId")).toString();
}

ProjectInfo onlyProject(const QString& library)
{
    ProjectRepository repository;
    QString error;
    require(repository.setLibraryRoot(library, &error), error);
    QStringList issues;
    const QList<ProjectInfo> projects = repository.listProjects(&issues);
    require(issues.isEmpty() && projects.size() == 1,
            issues.isEmpty() ? QStringLiteral("作品列表不是唯一") : issues.join(QLatin1Char('\n')));
    return projects.first();
}

void verifyImportReorderAndRestore()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建测试目录。"));
    const QString library = temporary.filePath(QStringLiteral("作品库"));
    const QString packages = temporary.filePath(QStringLiteral("资料包"));
    require(QDir().mkpath(packages), QStringLiteral("无法创建资料包目录。"));

    ProjectController controller;
    require(controller.setLibraryRoot(library)
                && controller.createProject(QStringLiteral("镜头媒体关联"), QString(),
                                            QStringLiteral("single_short"))
                && controller.createScene(),
            controller.errorMessage());
    const QString projectPath = controller.currentProjectPath();
    const QString sceneId = controller.scenes().first().toMap().value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId) && controller.createShot(sceneId), controller.errorMessage());
    const QString firstShotId = controller.shots().at(0).toMap().value(QStringLiteral("id")).toString();
    const QString secondShotId = controller.shots().at(1).toMap().value(QStringLiteral("id")).toString();
    require(controller.createVisualReference(sceneId), controller.errorMessage());
    const QString referenceId = controller.visualReferences().first().toMap()
                                    .value(QStringLiteral("id")).toString();
    require(controller.setVisualReferenceShot(referenceId, firstShotId, true),
            controller.errorMessage());
    save(controller);

    const QString sourcePath = temporary.filePath(QStringLiteral("片段.mp4"));
    QFile source(sourcePath);
    const QByteArray bytes("SceneForge media fixture; codec is intentionally not probed.");
    require(source.open(QIODevice::WriteOnly) && source.write(bytes) == bytes.size(),
            QStringLiteral("无法写入媒体测试文件。"));
    source.close();
    const QUrl sourceUrl = QUrl::fromLocalFile(sourcePath);

    require(!controller.importShotMediaAsset(firstShotId, QStringLiteral("audio"), sourceUrl,
                                              QStringLiteral("music")),
            QStringLiteral("视频扩展名被错误接受为声音素材。"));
    require(!controller.importShotMediaAsset(firstShotId, QStringLiteral("video"), sourceUrl,
                                              QStringLiteral("music")),
            QStringLiteral("不匹配的视频用途被接受。"));
    require(controller.importShotMediaAsset(firstShotId, QStringLiteral("video"), sourceUrl,
                                             QStringLiteral("picture")),
            controller.errorMessage());
    require(controller.importShotMediaAsset(secondShotId, QStringLiteral("video"), sourceUrl,
                                             QStringLiteral("video_reference")),
            controller.errorMessage());

    require(controller.mediaAssets().size() == 1,
            QStringLiteral("相同内容重复导入时没有复用作品素材。"));
    const QVariantMap asset = controller.mediaAssets().first().toMap();
    const QString assetId = asset.value(QStringLiteral("id")).toString();
    const QString relativePath = asset.value(QStringLiteral("relativePath")).toString();
    require(asset.value(QStringLiteral("available")).toBool()
                && QFileInfo(QDir(projectPath).filePath(relativePath)).size() == bytes.size()
                && asset.value(QStringLiteral("sha256")).toString().size() == 64
                && asset.value(QStringLiteral("sourceName")).toString() == QStringLiteral("片段.mp4"),
            QStringLiteral("媒体文件未复制到作品或来源元数据错误。"));

    require(controller.moveShot(firstShotId, 1), controller.errorMessage());
    save(controller);
    require(controller.shots().first().toMap().value(QStringLiteral("id")).toString() == secondShotId
                && linkedAssetId(findById(controller.shots(), firstShotId)) == assetId
                && linkedAssetId(findById(controller.shots(), secondShotId)) == assetId,
            QStringLiteral("镜头重排后媒体关联错配。"));
    const QVariantMap reorderedReference = findById(controller.visualReferences(), referenceId);
    require(reorderedReference.value(QStringLiteral("shotIds")).toStringList()
                == QStringList{firstShotId},
            QStringLiteral("镜头重排后图片参考关联错配。"));

    require(controller.setShotMediaAsset(secondShotId, assetId, QStringLiteral("picture"), false),
            controller.errorMessage());
    save(controller);
    require(linkedAssetId(findById(controller.shots(), firstShotId)) == assetId
                && findById(controller.shots(), secondShotId)
                       .value(QStringLiteral("mediaAssets")).toList().isEmpty()
                && controller.mediaAssets().first().toMap().value(QStringLiteral("linkedShotCount")).toInt() == 1,
            QStringLiteral("解除单个镜头关联时删除了共享素材或其他关系。"));
    require(controller.setShotMediaAsset(secondShotId, assetId,
                                          QStringLiteral("video_reference"), true),
            controller.errorMessage());
    save(controller);
    const QVariantMap routeBaseline = controller.storyboardVersionBaseline();
    require(controller.hasOpenProject() && controller.saveStatus() == QStringLiteral("saved")
                && QJsonObject::fromVariantMap(routeBaseline)
                    == QJsonObject::fromVariantMap(controller.storyboardVersionBaseline()),
            QStringLiteral("创建路线版本前提不满足。"));
    const bool createdRoute = controller.createStoryboardVersion(routeBaseline, QStringLiteral("含媒体关联的路线"));
    require(createdRoute,
            QStringLiteral("创建含媒体关联的分镜版本失败，error='%1'，已存在版本数=%2。")
                .arg(controller.errorMessage()).arg(controller.storyboardVersions().size()));
    const QString routeVersionId = controller.storyboardVersions().first().toMap()
                                       .value(QStringLiteral("id")).toString();
    require(controller.setShotMediaAsset(secondShotId, assetId,
                                          QStringLiteral("video_reference"), false),
            controller.errorMessage());
    save(controller);
    const QVariantMap restoreBaseline = controller.storyboardVersionBaseline();
    const QVariantMap routePreview = controller.previewStoryboardVersion(restoreBaseline, routeVersionId);
    require(routePreview.value(QStringLiteral("canRestore")).toBool()
                && routePreview.value(QStringLiteral("changedCount")).toInt() > 0,
            QStringLiteral("分镜路线未识别媒体关联差异或错误地阻止恢复。"));
    require(controller.restoreStoryboardVersion(restoreBaseline, routeVersionId),
            QStringLiteral("恢复含媒体关联的分镜版本失败：") + controller.errorMessage());
    save(controller);
    require(linkedAssetId(findById(controller.shots(), secondShotId)) == assetId,
            QStringLiteral("恢复分镜路线时没有恢复镜头的媒体关联。"));
    require(controller.closeProject() && controller.openProject(projectPath), controller.errorMessage());
    require(controller.mediaAssets().size() == 1
                && linkedAssetId(findById(controller.shots(), firstShotId)) == assetId
                && linkedAssetId(findById(controller.shots(), secondShotId)) == assetId,
            QStringLiteral("保存并重开后镜头媒体关系丢失。"));

    require(controller.previewProjectPackage(QUrl::fromLocalFile(packages), QVariantMap{}),
            controller.errorMessage());
    const QString packagePath = controller.projectPackagePreview()
                                    .value(QStringLiteral("targetPath")).toString();
    require(controller.confirmProjectPackage(), controller.errorMessage());
    require(controller.closeProject(), controller.errorMessage());

    const QString restoredLibrary = temporary.filePath(QStringLiteral("恢复库"));
    require(QDir().mkpath(restoredLibrary), QStringLiteral("无法创建恢复库目录。"));
    ProjectInfo restored;
    QString error;
    require(ProjectPackageService::restorePackage(packagePath, restoredLibrary, &restored, &error), error);
    ProjectController restoredController;
    require(restoredController.setLibraryRoot(restoredLibrary)
                && restoredController.openProject(restored.path),
            restoredController.errorMessage());
    require(restoredController.mediaAssets().size() == 1
                && restoredController.mediaAssets().first().toMap().value(QStringLiteral("available")).toBool()
                && linkedAssetId(findById(restoredController.shots(), firstShotId)) == assetId
                && linkedAssetId(findById(restoredController.shots(), secondShotId)) == assetId,
            QStringLiteral("纳入媒体文件的资料包没有恢复原件及镜头关系。"));
    require(restoredController.closeProject(), restoredController.errorMessage());

    ProjectInfo restoredInfo = onlyProject(restoredLibrary);
    ProjectPackageContents withoutMedia;
    withoutMedia.media = false;
    const QString omittedPackage = temporary.filePath(QStringLiteral("排除媒体.sfpackage"));
    require(ProjectPackageService::createPackage(restoredInfo, omittedPackage, withoutMedia,
                                                  &error), error);
    const QString omittedLibrary = temporary.filePath(QStringLiteral("排除媒体恢复库"));
    require(QDir().mkpath(omittedLibrary), QStringLiteral("无法创建排除媒体恢复库目录。"));
    ProjectInfo omitted;
    require(ProjectPackageService::restorePackage(omittedPackage, omittedLibrary, &omitted, &error), error);
    ProjectController omittedController;
    require(omittedController.setLibraryRoot(omittedLibrary)
                && omittedController.openProject(omitted.path), omittedController.errorMessage());
    const QVariantMap omittedAsset = omittedController.mediaAssets().first().toMap();
    require(!omittedAsset.value(QStringLiteral("available")).toBool()
                && linkedAssetId(findById(omittedController.shots(), firstShotId)) == assetId
                && linkedAssetId(findById(omittedController.shots(), secondShotId)) == assetId,
            QStringLiteral("排除媒体文件的资料包未保留关系并呈现缺失状态。"));
}

void verifyBatchContinuesAfterFailure()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Batch", {}, "single_short") && c.createScene(), c.errorMessage());
    require(c.createShot(c.scenes().first().toMap().value("id").toString()), c.errorMessage());
    const auto shot = c.shots().first().toMap().value("id").toString();
    QFile subtitle(root.filePath("valid.srt"));
    require(subtitle.open(QIODevice::WriteOnly) && subtitle.write("1\n00:00:00,000 --> 00:00:01,000\n字幕\n") > 0, "fixture"); subtitle.close();
    const auto result = c.importShotMediaAssets(shot, "subtitle", {QUrl::fromLocalFile(root.filePath("missing.srt")),
        QUrl::fromLocalFile(subtitle.fileName()), QUrl::fromLocalFile(root.filePath("unsupported.exe"))}, "subtitle_reference");
    require(result.size() == 3 && !result[0].toMap().value("success").toBool()
        && result[1].toMap().value("success").toBool() && !result[2].toMap().value("success").toBool()
        && c.mediaAssets().size() == 1 && !result[0].toMap().value("message").toString().isEmpty(), "batch did not retain per-file outcomes");
}

void verifyAudioUsageCanBeChangedAndRestored()
{
    QTemporaryDir temporary;
    require(temporary.isValid(), QStringLiteral("无法创建声音用途测试目录。"));
    ProjectController controller;
    require(controller.setLibraryRoot(temporary.filePath(QStringLiteral("作品库")))
                && controller.createProject(QStringLiteral("声音用途"), QString())
                && controller.createScene(),
            controller.errorMessage());
    const QString sceneId = controller.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId), controller.errorMessage());
    const QString shotId = controller.shots().first().toMap()
                               .value(QStringLiteral("id")).toString();
    const QString audioPath = temporary.filePath(QStringLiteral("voice.mp3"));
    QFile audio(audioPath);
    const QByteArray bytes("SceneForge audio association fixture");
    require(audio.open(QIODevice::WriteOnly) && audio.write(bytes) == bytes.size(),
            QStringLiteral("无法创建声音用途测试文件。"));
    audio.close();
    require(controller.importShotMediaAsset(shotId, QStringLiteral("audio"),
                                             QUrl::fromLocalFile(audioPath),
                                             QStringLiteral("sound_effect")),
            controller.errorMessage());
    const QString assetId = controller.mediaAssets().first().toMap()
                                .value(QStringLiteral("id")).toString();
    require(controller.setShotMediaAsset(shotId, assetId, QStringLiteral("sound_effect"), false)
                && controller.setShotMediaAsset(shotId, assetId, QStringLiteral("narration"), true),
            controller.errorMessage());
    save(controller);
    const QString projectPath = controller.currentProjectPath();
    require(controller.closeProject() && controller.openProject(projectPath),
            controller.errorMessage());
    const QVariantList links = controller.shots().first().toMap()
                                   .value(QStringLiteral("mediaAssets")).toList();
    require(links.size() == 1
                && links.first().toMap().value(QStringLiteral("usage")).toString()
                       == QStringLiteral("narration"),
            QStringLiteral("声音素材重新关联后未保存逐素材用途。"));
}

void verifySchemaMigration(const QString& libraryName, int sourceVersion)
{
    QTemporaryDir temporary;
    ProjectController controller;
    const QString library = temporary.filePath(libraryName);
    require(controller.setLibraryRoot(library)
                && controller.createProject(QStringLiteral("媒体迁移"), QString()),
            controller.errorMessage());
    const QString projectPath = controller.currentProjectPath();
    require(controller.closeProject(), controller.errorMessage());

    ProjectRepository repository;
    QString error;
    require(repository.setLibraryRoot(library, &error), error);
    ProjectInfo project;
    require(repository.openProject(projectPath, &project, &error), error);
    ProjectDraft draft;
    require(repository.loadDraft(&draft, &error), error);
    repository.closeProject();

    const QString connectionName = QStringLiteral("shot-media-migration-test");
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(QDir(projectPath).filePath(QStringLiteral("project.sqlite")));
        require(database.open(), database.lastError().text());
        QSqlQuery query(database);
        bool migratedSchemaPrepared = query.exec(QStringLiteral("DROP TABLE IF EXISTS voice_authorizations")) && query.exec(QStringLiteral("DROP TABLE IF EXISTS sound_cues")) && query.exec(QStringLiteral("DROP TABLE IF EXISTS dialogue_lines"))
            && query.exec(QStringLiteral("DROP TABLE IF EXISTS voice_profiles"))
            && query.exec(QStringLiteral("DROP TABLE shot_media_assets"))
            && query.exec(QStringLiteral("DROP TABLE media_assets"));
        if (sourceVersion == 20) {
            migratedSchemaPrepared = migratedSchemaPrepared
                && query.exec(QStringLiteral("ALTER TABLE shots DROP COLUMN design_candidates_json"));
        }
        migratedSchemaPrepared = migratedSchemaPrepared
            && query.exec("DROP TABLE IF EXISTS edit_sequence_history") && query.exec("DROP TABLE IF EXISTS edit_sequence_versions") && query.exec("DROP TABLE IF EXISTS subtitle_tracks")
            && query.exec(QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs"))
            && query.exec(QStringLiteral("PRAGMA user_version=%1").arg(sourceVersion));
        require(migratedSchemaPrepared, query.lastError().text());
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    require(repository.openProject(projectPath, &project, &error), error);
    require(repository.loadDraft(&draft, &error) && draft.mediaAssets.isEmpty(), error);
    repository.closeProject();
}

void verifySchemaTwentyTwoUpgradePreservesMedia()
{
    QTemporaryDir temporary;
    const QString sourcePath = temporary.filePath(QStringLiteral("already-imported.mp4"));
    QFile source(sourcePath);
    require(source.open(QIODevice::WriteOnly)
                && source.write(QByteArrayLiteral("mp4-fixture")) > 0,
            QStringLiteral("无法创建视频媒体迁移样本。"));
    source.close();

    const QString library = temporary.filePath(QStringLiteral("库22"));
    ProjectController controller;
    require(controller.setLibraryRoot(library)
                && controller.createProject(QStringLiteral("schema 22 媒体升级"), QString())
                && controller.createScene(), controller.errorMessage());
    const QString sceneId = controller.scenes().first().toMap()
                                .value(QStringLiteral("id")).toString();
    require(controller.createShot(sceneId), controller.errorMessage());
    const QString shotId = controller.shots().first().toMap()
                               .value(QStringLiteral("id")).toString();
    require(controller.importShotMediaAsset(shotId, QStringLiteral("video"),
                QUrl::fromLocalFile(sourcePath), QStringLiteral("video_reference")),
            controller.errorMessage());
    const QString projectPath = controller.currentProjectPath();
    require(controller.closeProject(), controller.errorMessage());

    const QString connectionName = QStringLiteral("schema-22-media-upgrade-")
                                   + QUuid::createUuid().toString(QUuid::WithoutBraces);
    {
        QSqlDatabase database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName);
        database.setDatabaseName(QDir(projectPath).filePath(QStringLiteral("project.sqlite")));
        require(database.open(), database.lastError().text());
        QSqlQuery query(database);
        require(query.exec(QStringLiteral("DROP TABLE IF EXISTS voice_authorizations")) && query.exec(QStringLiteral("DROP TABLE IF EXISTS sound_cues")) && query.exec(QStringLiteral("DROP TABLE IF EXISTS dialogue_lines"))
            && query.exec(QStringLiteral("DROP TABLE IF EXISTS voice_profiles"))
                && query.exec("DROP TABLE IF EXISTS edit_sequence_history") && query.exec("DROP TABLE IF EXISTS edit_sequence_versions") && query.exec("DROP TABLE IF EXISTS subtitle_tracks") && query.exec(QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")) && query.exec(QStringLiteral("PRAGMA user_version=22")), query.lastError().text());
        database.close();
    }
    QSqlDatabase::removeDatabase(connectionName);

    ProjectRepository repository;
    QString error;
    require(repository.setLibraryRoot(library, &error), error);
    ProjectInfo project;
    require(repository.openProject(projectPath, &project, &error), error);
    ProjectDraft draft;
    require(repository.loadDraft(&draft, &error), error);
    const auto shot = std::find_if(draft.episodes.first().shots.cbegin(),
        draft.episodes.first().shots.cend(), [&shotId](const ShotDraft& item) {
            return item.id == shotId;
        });
    require(draft.mediaAssets.size() == 1 && shot != draft.episodes.first().shots.cend()
                && shot->mediaAssets.size() == 1
                && shot->mediaAssets.first().usage == QStringLiteral("video_reference"),
            QStringLiteral("schema 22 到 23 迁移丢失了既有媒体或镜头关系。"));
    const QString checkConnectionName = QStringLiteral("schema-23-media-foreign-keys-")
                                        + QUuid::createUuid().toString(QUuid::WithoutBraces);
    QSqlDatabase check = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), checkConnectionName);
    check.setDatabaseName(QDir(projectPath).filePath(QStringLiteral("project.sqlite")));
    require(check.open(), check.lastError().text());
    QSqlQuery foreignKeys(check);
    require(foreignKeys.exec(QStringLiteral("PRAGMA foreign_key_check"))
                && !foreignKeys.next(),
            QStringLiteral("schema 23 媒体关系迁移后外键校验失败。"));
    check.close();
    QSqlDatabase::removeDatabase(checkConnectionName);
    repository.closeProject();
}

} // namespace

int main(int argc, char* argv[])
{
    QCoreApplication application(argc, argv);
    try {
        verifyImportReorderAndRestore();
        verifyBatchContinuesAfterFailure();
        verifyAudioUsageCanBeChangedAndRestored();
        verifySchemaMigration(QStringLiteral("迁移库21"), 21);
        verifySchemaMigration(QStringLiteral("迁移库20"), 20);
        verifySchemaTwentyTwoUpgradePreservesMedia();
        std::cout << "Shot media asset tests passed.\n";
        return 0;
    } catch (const std::exception& exception) {
        std::cerr << exception.what() << '\n';
        return 1;
    }
}
