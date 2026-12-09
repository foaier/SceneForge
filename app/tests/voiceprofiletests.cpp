#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/projectrepository.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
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
void require(bool condition, const QString& message,
             const std::source_location location = std::source_location::current())
{
    if (!condition) throw std::runtime_error((QString::number(location.line()) + QStringLiteral(": ") + message).toStdString());
}
void save(ProjectController& controller)
{
    controller.retrySave();
    QEventLoop loop;
    QObject::connect(&controller, &ProjectController::saveStatusChanged, &loop, [&] {
        if (controller.saveStatus() == QStringLiteral("saved") || controller.saveStatus() == QStringLiteral("failed")) loop.quit();
    });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    if (controller.saveStatus() != QStringLiteral("saved")) loop.exec();
    require(controller.saveStatus() == QStringLiteral("saved"), controller.errorMessage());
}
QString id(const QVariantList& items, qsizetype index = 0) { return items[index].toMap().value("id").toString(); }
QVariantMap settings(const QVariantMap& snapshot) { return snapshot.value("effective").toMap().value("settings").toMap(); }
void withDatabase(const QString& file, const std::function<void(QSqlDatabase&)>& action)
{
    const QString connection = QUuid::createUuid().toString();
    {
        auto database = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connection);
        database.setDatabaseName(file);
        require(database.open(), database.lastError().text());
        action(database);
        database.close();
    }
    QSqlDatabase::removeDatabase(connection);
}
void sql(QSqlDatabase& database, const QString& statement)
{
    QSqlQuery query(database);
    require(query.exec(statement), query.lastError().text());
}
QByteArray bytes(const QString& path)
{
    QFile file(path);
    require(file.open(QIODevice::ReadOnly), file.errorString());
    return file.readAll();
}

void verifyProfilesAndScopes()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject(QStringLiteral("声音设定"), {}, "series")
        && c.createBibleItem("character", QStringLiteral("林岚"), {}), c.errorMessage());
    const QString character = id(c.bibleItems()), firstEpisode = c.currentEpisodeId(), path = c.currentProjectPath();
    auto baseline = c.voiceProfileSnapshot(character, "中文", false);
    require(!baseline.isEmpty() && c.voiceProfiles().isEmpty(), QStringLiteral("新角色声音设定未初始化"));
    for (const QVariantMap& invalid : {QVariantMap{{"traits", 8}}, QVariantMap{{"unknown", "x"}},
                                      QVariantMap{{"traits", QString(4001, QChar(0x58F0))}}}) {
        require(!c.saveVoiceProfile(baseline, invalid) && c.voiceProfiles().isEmpty(), QStringLiteral("非法声音设定被写入"));
    }
    const QVariantMap voice{{"traits", QStringLiteral("温暖、低沉")}, {"pitch", QStringLiteral("中低音")},
        {"pace", QStringLiteral("偏慢")}, {"expression", QStringLiteral("克制")},
        {"emotionRange", QStringLiteral("平静到坚定")}, {"dialogueExample", QStringLiteral("我会等到天亮。")},
        {"pronunciation", QStringLiteral("林岚读 lín lán")}};
    require(c.saveVoiceProfile(baseline, voice), c.errorMessage());
    require(!c.saveVoiceProfile(baseline, {{"traits", "stale"}}), QStringLiteral("旧声音窗口覆盖了已保存内容"));
    baseline = c.voiceProfileSnapshot(character, "中文", true);
    require(baseline.value("inherited").toBool() && settings(baseline) == voice, QStringLiteral("本集未沿用作品级声音"));
    auto override = voice;
    override["traits"] = QStringLiteral("本集回忆采用稚嫩声音");
    require(c.saveVoiceProfile(baseline, override) && c.createEpisode(QStringLiteral("第二集")), c.errorMessage());
    require(settings(c.voiceProfileSnapshot(character, "中文", true)) == voice, QStringLiteral("单集声音覆盖泄露到其他集"));
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(character, "English", false), {{"traits", "Warm"}, {"pronunciation", "Lin Lan"}}), c.errorMessage());
    require(settings(c.voiceProfileSnapshot(character, "中文", false)) == voice
        && settings(c.voiceProfileSnapshot(character, "english", false)).value("traits") == "Warm", QStringLiteral("语言版本未隔离或大小写身份重复"));
    const auto secondBaseline = c.voiceProfileSnapshot(character, "中文", true);
    require(c.selectEpisode(firstEpisode) && !c.saveVoiceProfile(secondBaseline, voice), QStringLiteral("切换剧集后接受了旧范围"));
    require(c.duplicateEpisode(firstEpisode), c.errorMessage());
    require(settings(c.voiceProfileSnapshot(character, "中文", true)) == override, QStringLiteral("复制剧集丢失声音覆盖"));
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", true), {}, true), c.errorMessage());
    require(settings(c.voiceProfileSnapshot(character, "中文", true)) == voice, QStringLiteral("清除覆盖没有恢复作品级设定"));
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(firstEpisode), c.errorMessage());
    save(c);
    const auto profiles = c.voiceProfiles();
    require(c.closeProject() && c.openProject(path) && c.selectEpisode(firstEpisode)
        && c.voiceProfiles() == profiles && settings(c.voiceProfileSnapshot(character, "中文", true)) == override, c.errorMessage());
    require(c.setBibleItemCertaintyStatus(character, "immutable"), c.errorMessage());
    require(!c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", false), voice), QStringLiteral("禁止改变的角色仍可改声音"));
    require(c.setBibleItemCertaintyStatus(character, "confirmed"), c.errorMessage());
    save(c);

    const auto current = c.voiceProfileSnapshot(character, "中文", false);
    const QString databasePath = QDir(path).filePath("project.sqlite");
    withDatabase(databasePath, [](auto& db) { sql(db, "CREATE TRIGGER reject_voice BEFORE INSERT ON voice_profiles BEGIN SELECT RAISE(ABORT,'controlled failure'); END"); });
    require(!c.saveVoiceProfile(current, {{"traits", "failed"}}) && c.voiceProfiles() == profiles,
        QStringLiteral("保存失败改变声音设定或丢失既有覆盖"));
    withDatabase(databasePath, [](auto& db) { sql(db, "DROP TRIGGER reject_voice"); });
    require(c.closeProject() && c.openProject(path) && c.voiceProfiles() == profiles, c.errorMessage());
    require(c.removeBibleItem(character), c.errorMessage());
    save(c);
    require(c.voiceProfiles().isEmpty() && c.closeProject(), QStringLiteral("角色删除后留下失效声音覆盖"));
}

void verifyStructureAndPackages()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Voice package", {}, "series")
        && c.createBibleItem("character", "Actor", {}) && c.createScene() && c.createScene(), c.errorMessage());
    const QString character = id(c.bibleItems()), firstEpisode = c.currentEpisodeId();
    const QString boundary = id(c.scenes(), 1);
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", false), {{"traits", "base"}})
        && c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", true), {{"traits", "override"}}), c.errorMessage());
    require(c.applyStoryStructure(c.storyStructureSnapshot(), "split_episode", firstEpisode, boundary), c.errorMessage());
    const QString secondEpisode = id(c.episodes(), 1);
    require(c.selectEpisode(secondEpisode) && settings(c.voiceProfileSnapshot(character, "中文", true)).value("traits") == "override", QStringLiteral("拆分剧集丢失声音设定"));
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", true), {{"traits", "different"}})
        && c.selectEpisode(firstEpisode), c.errorMessage());
    const auto before = c.storyStructureSnapshot();
    require(c.previewStoryStructure(before, "merge_episode", firstEpisode, {}).isEmpty()
        && !c.applyStoryStructure(before, "merge_episode", firstEpisode, {}) && c.storyStructureSnapshot() == before,
        QStringLiteral("合并冲突声音设定未阻止或改变原结构"));
    require(c.selectEpisode(secondEpisode)
        && c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", true), {}, true)
        && c.selectEpisode(firstEpisode), c.errorMessage());
    require(!c.applyStoryStructure(c.storyStructureSnapshot(), "merge_episode", firstEpisode, {}),
        QStringLiteral("合并时把一侧覆盖静默应用到另一侧继承作品设定的剧集"));
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", true), {}, true)
        && c.applyStoryStructure(c.storyStructureSnapshot(), "merge_episode", firstEpisode, {}), c.errorMessage());
    const QString path = c.currentProjectPath();
    const auto profiles = c.voiceProfiles();
    require(c.closeProject(), c.errorMessage());
    QString error;
    ProjectRepository repository;
    ProjectInfo source;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &source, &error), error);
    repository.closeProject();
    for (bool includeBible : {true, false}) {
        ProjectPackageContents contents;
        contents.creativeBible = includeBible;
        const auto package = root.filePath(includeBible ? "with-voices.sfpackage" : "without-voices.sfpackage");
        ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
        require(c.openProject(restored.path), c.errorMessage());
        require(includeBible ? c.voiceProfiles() == profiles : c.voiceProfiles().isEmpty(), QStringLiteral("资料包丢失声音设定或泄露排除的设定"));
        if (!includeBible) {
            const auto history = QJsonDocument::fromVariant(c.projectHistory()).toJson();
            require(!history.contains("override"), QStringLiteral("被排除的声音设定从历史泄露"));
        }
        require(c.closeProject(), c.errorMessage());
    }
}

void verifyMigrationAndCorruption()
{
    QTemporaryDir root;
    ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Voice migration", {}), c.errorMessage());
    const QString path = c.currentProjectPath(), databasePath = QDir(path).filePath("project.sqlite");
    const QString projectId = c.currentProjectId();
    require(c.closeProject(), c.errorMessage());
    withDatabase(databasePath, [](auto& db) { sql(db, "DROP TABLE IF EXISTS voice_authorizations"); sql(db, "DROP TABLE sound_cues"); sql(db, "DROP TABLE dialogue_lines"); sql(db, "DROP TABLE voice_profiles"); sql(db, "DROP TABLE IF EXISTS edit_sequence_history"); sql(db, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(db, "DROP TABLE IF EXISTS subtitle_tracks"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=23"); });
    require(c.openProject(path) && c.currentProjectId() == projectId && c.voiceProfiles().isEmpty(), c.errorMessage());
    require(c.closeProject(), c.errorMessage());
    const auto backups = QDir(QDir(path).filePath("backups/migrations")).entryInfoList({"before-schema-24-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, QStringLiteral("声音存储升级没有迁移前备份"));
    withDatabase(backups.first().absoluteFilePath(), [](auto& db) {
        QSqlQuery query(db);
        require(query.exec("PRAGMA user_version") && query.next() && query.value(0).toInt() == 23
            && !db.tables().contains("voice_profiles"), QStringLiteral("迁移备份不是原版本"));
    });
    // 同名表冲突必须拒绝升级，不能把未知结构当作声音设定表接受。
    withDatabase(databasePath, [](auto& db) { sql(db, "DROP TABLE dialogue_lines"); sql(db, "DROP TABLE IF EXISTS edit_sequence_history"); sql(db, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(db, "DROP TABLE IF EXISTS subtitle_tracks"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=23"); });
    const auto original = bytes(databasePath);
    require(!c.openProject(path) && bytes(databasePath) == original, QStringLiteral("升级冲突未回滚"));
    withDatabase(databasePath, [](auto& db) { sql(db, "DROP TABLE IF EXISTS voice_authorizations"); sql(db, "DROP TABLE sound_cues"); sql(db, "DROP TABLE voice_profiles"); });
    require(c.openProject(path) && c.createBibleItem("character", "Actor", {}), c.errorMessage());
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(id(c.bibleItems()), "中文", false), {{"traits", "voice"}}), c.errorMessage());
    require(c.closeProject(), c.errorMessage());
    withDatabase(databasePath, [](auto& db) { sql(db, "UPDATE voice_profiles SET settings_json='{\"traits\":42}'"); });
    const auto corrupt = bytes(databasePath);
    require(!c.openProject(path) && bytes(databasePath) == corrupt, QStringLiteral("损坏声音设定被静默接受或清空"));
}
} // 匿名命名空间

int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests");
    QCoreApplication::setApplicationName("VoiceProfileTests");
    try {
        verifyProfilesAndScopes();
        verifyStructureAndPackages();
        verifyMigrationAndCorruption();
        std::cout << "Voice profiles, scope inheritance, languages, atomic saves, structure, packages and migration passed.\n";
        return 0;
    } catch (const std::exception& error) {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
