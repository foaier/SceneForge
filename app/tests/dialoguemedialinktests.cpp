#include "../src/media/dialoguemediacheckcontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "videofixture.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer time; time.start();
    while (!done() && time.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec(); }
    require(done(), "async deadline");
}
QString id(const QVariantList& values) { return values.first().toMap().value("id").toString(); }
QByteArray read(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& value) { QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(value) == value.size(), "write fixture"); }
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement), q.lastError().text()); }
struct Fixture {
    project::ProjectController c;
    media::DialogueAudioController recordings{&c};
    media::DialogueMediaCheckController check{&c};
    QString path, line, candidate, video, subtitle, shot, character, database, storedSubtitle, english;
    QByteArray subtitleBytes;
    explicit Fixture(const QString& root) {
        QDir().mkpath(root); QString error;
        const auto movie = QDir(root).filePath("picture.mp4"), wave = QDir(root).filePath("recording.wav"), sub = QDir(root).filePath("line.srt");
        require(writeVideoFixture(movie, &error) && writeSilentWave(wave), error);
        subtitleBytes = QStringLiteral("1\n00:00:00,000 --> 00:00:00,800\n天亮后见。\n\n2\n00:00:00,100 --> 00:00:00,900\n另一句话\n").toUtf8(); write(sub, subtitleBytes);
        require(c.setLibraryRoot(QDir(root).filePath("library")) && c.createProject("Saved media", {}, "series")
            && c.createScene() && c.createBibleItem("character", "Actor", {}), c.errorMessage());
        character = id(c.bibleItems()); require(c.createShot(id(c.scenes())), c.errorMessage()); shot = id(c.shots());
        require(c.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(movie), "video_reference")
            && c.importShotMediaAsset(shot, "subtitle", QUrl::fromLocalFile(sub), "subtitle_reference"), c.errorMessage());
        path = c.currentProjectPath(); database = QDir(path).filePath("project.sqlite");
        for (const auto& item : c.mediaAssets()) {
            const auto asset = item.toMap();
            if (asset.value("mediaType") == "video") video = asset.value("id").toString();
            if (asset.value("mediaType") == "subtitle") { subtitle = asset.value("id").toString(); storedSubtitle = QDir(path).filePath(asset.value("relativePath").toString()); }
        }
        require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "天亮后见。"}, {"language", "中文"},
            {"speakerKind", "character"}, {"characterId", character}, {"delivery", QVariantMap{}}}), c.errorMessage()); line = id(c.dialogueLines());
        require(c.saveDialogueLine(c.newDialogueSnapshot({}, {}, line), {{"text", "See you at dawn."}, {"language", "English"},
            {"speakerKind", "character"}, {"characterId", character}, {"delivery", QVariantMap{}}}), c.errorMessage());
        english = c.dialogueLines().last().toMap().value("id").toString();
        require(recordings.importRecording(line, QUrl::fromLocalFile(wave), "Original", "Self-created silence", "unknown", {}), recordings.message());
        waitFor([&] { return !recordings.busy(); }); require(recordings.status() == "completed", recordings.message());
        candidate = id(c.dialogueAudioSnapshot(line).value("candidates").toList());
        require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate, {{"shotId", shot}, {"status", "accepted"}}), c.errorMessage());
    }
    QVariantMap status() const { return c.dialogueMediaLinkStatus(line, candidate); }
    QVariantMap link() const { return status().value("link").toMap(); }
    void inspect(int cue = 1, bool subtitles = true) {
        require(check.start(line, candidate, video, subtitles ? subtitle : QString{}, subtitles), check.message());
        waitFor([&] { return !check.busy(); }); require(!check.report().isEmpty(), check.message());
        if (subtitles) require(check.compareSubtitle(cue, true), "explicit cue comparison failed");
    }
    void confirm() {
        require(check.saveSelection(true), check.message()); waitFor([&] { return !check.busy(); });
        require(status().value("status") == "linked", check.message());
    }
};
void workflow(const QString& root)
{
    Fixture f(root); const auto original = f.c.dialogueAudioSnapshot(f.line), translation = f.c.dialogueAudioSnapshot(f.english);
    require(f.status().value("status") == "unlinked" && !f.check.saveSelection(true), "implicit relation created");
    f.inspect(); require(f.c.dialogueAudioSnapshot(f.line) == original && !f.check.saveSelection(false), "read-only/confirmation boundary lost");
    require(f.check.saveSelection(true), f.check.message()); require(f.c.audioIoBusy() && !f.c.closeProject(), "confirm did not reverify IO");
    waitFor([&] { return !f.check.busy(); }); const auto saved = f.link();
    require(!saved.isEmpty() && saved.value("cue").toMap().value("index").toInt() == 1
        && f.c.dialogueAudioSnapshot(f.english) == translation && f.c.dialogueAudioReview("中文").value("linkedCount").toInt() == 1,
        "saved relation/translation isolation/review missing: " + f.check.message());
    require(f.c.closeProject() && f.c.openProject(f.path) && f.link() == saved && f.status().value("status") == "linked", f.c.errorMessage());
    require(f.check.recheckSaved(f.line, f.candidate), f.check.message()); waitFor([&] { return !f.check.busy(); });
    require(f.check.comparison().value("cue").toMap().value("text") == "天亮后见。" && f.link() == saved, "recheck guessed cue or changed confirmation");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"placementSeconds", .2}}), f.c.errorMessage());
    require(f.status().value("status") == "needs_review" && f.check.report().isEmpty() && !f.check.recheckSaved(f.line, f.candidate)
        && f.c.dialogueAudioReview("中文").value("linkedCount").toInt() == 0 && f.link() == saved, "stale placement silently rebound");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"placementSeconds", 0}}), f.c.errorMessage());
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"clipStartSeconds", .1}}), f.c.errorMessage());
    require(f.status().value("status") == "needs_review" && f.link() == saved, "changed recording cut did not invalidate relation");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"clipStartSeconds", 0}}), f.c.errorMessage());
    const auto originalLine = f.c.dialogueLineSnapshot(f.line).value("line").toMap();
    QVariantMap fields;
    for (const auto& key : {"text", "language", "speakerKind", "characterId", "delivery"}) fields.insert(key, originalLine.value(key));
    auto alteredFields = fields; alteredFields.insert("text", "等到天亮再见。");
    require(f.c.saveDialogueLine(f.c.dialogueLineSnapshot(f.line), alteredFields) && f.status().value("status") == "needs_review"
        && f.link() == saved && f.c.dialogueAudioSnapshot(f.english).value("candidates") == translation.value("candidates"), "changed dialogue reassigned relation/audio");
    require(f.c.saveDialogueLine(f.c.dialogueLineSnapshot(f.line), fields), f.c.errorMessage());
    alteredFields = fields; alteredFields.insert("language", "English");
    require(f.c.saveDialogueLine(f.c.dialogueLineSnapshot(f.line), alteredFields) && f.status().value("status") == "needs_review", "language change reused confirmed scope");
    require(f.c.saveDialogueLine(f.c.dialogueLineSnapshot(f.line), fields), f.c.errorMessage());
    alteredFields = fields; alteredFields.insert("speakerKind", "narration"); alteredFields.insert("characterId", "");
    require(f.c.saveDialogueLine(f.c.dialogueLineSnapshot(f.line), alteredFields) && f.status().value("status") == "needs_review", "speaker change reused confirmation");
    require(f.c.saveDialogueLine(f.c.dialogueLineSnapshot(f.line), fields), f.c.errorMessage());
    f.inspect(2); require(f.check.saveSelection(true), f.check.message()); f.check.cancel(); waitFor([&] { return !f.check.busy(); });
    require(f.link() == saved, "cancelled confirmation committed");
    f.inspect(2);
    db(f.database, [](auto& connection) { sql(connection, "CREATE TRIGGER deny_link BEFORE INSERT ON dialogue_lines BEGIN SELECT RAISE(ABORT,'controlled link failure'); END"); });
    require(f.check.saveSelection(true), f.check.message()); waitFor([&] { return !f.check.busy(); });
    require(f.link() == saved && f.check.message().contains("controlled link failure"), "failed save changed relation");
    db(f.database, [](auto& connection) { sql(connection, "DROP TRIGGER deny_link"); });
    f.inspect(2); auto changed = f.subtitleBytes; changed[changed.size() - 2] ^= 1; write(f.storedSubtitle, changed);
    require(f.check.saveSelection(true), f.check.message()); waitFor([&] { return !f.check.busy(); });
    require(f.link() == saved && f.check.report().isEmpty() && f.check.message().contains("不一致"), "changed source confirmed from old report"); write(f.storedSubtitle, f.subtitleBytes);
    auto wrong = saved, input = saved.value("input").toMap(); input.insert("text", "wrong"); wrong.insert("input", input);
    require(!f.c.saveDialogueMediaLink(f.c.dialogueAudioSnapshot(f.line), f.candidate, wrong) && f.link() == saved, "wrong dialogue identity accepted");
    require(f.c.setShotMediaAsset(f.shot, f.video, "video_reference", false), f.c.errorMessage());
    require(f.status().value("status") == "needs_review" && !f.check.recheckSaved(f.line, f.candidate), "detached video remained current");
    require(f.c.setShotMediaAsset(f.shot, f.video, "video_reference", true), f.c.errorMessage());
    f.inspect(0, false); f.confirm(); require(f.link().value("subtitleAssetId").toString().isEmpty() && f.link().value("cue").toMap().isEmpty(), "video-only association retained subtitle");
    require(!f.check.removeSaved(f.line, f.candidate, saved, true), "stale window removed a newer relation");
    require(!f.check.removeSaved(f.line, f.candidate, f.link(), false) && f.check.removeSaved(f.line, f.candidate, f.link(), true)
        && f.status().value("status") == "unlinked" && read(f.storedSubtitle) == f.subtitleBytes, "remove touched original or lacked confirmation");
    std::cout << "PASS explicit save/recheck, reopen, languages, cancellation, DB rollback, source tampering, stale positions/identity/detachment and removal\n";
}
void copiesAndPackages(const QString& root)
{
    Fixture f(root); f.inspect(); f.confirm(); const auto saved = f.link(); const auto episode = f.c.currentEpisodeId();
    require(f.c.closeProject(), f.c.errorMessage());
    db(f.database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=29"); });
    require(f.c.openProject(f.path) && f.link() == saved && f.status().value("status") == "linked",
        "v30 changed existing confirmed relation: " + f.c.errorMessage());
    require(f.c.duplicateEpisode(episode), f.c.errorMessage()); f.c.retrySave(); waitFor([&] { return f.c.saveStatus() == "saved"; });
    const auto copiedLine = id(f.c.dialogueLines()), copiedAudio = id(f.c.dialogueAudioSnapshot(copiedLine).value("candidates").toList());
    require(f.c.dialogueMediaLinkStatus(copiedLine, copiedAudio).value("status") == "needs_review", "episode copy inherited confirmation");
    require(f.check.start(copiedLine, copiedAudio, f.video, f.subtitle, true), f.check.message()); waitFor([&] { return !f.check.busy(); });
    require(f.check.compareSubtitle(1, true) && f.check.saveSelection(true), f.check.message()); waitFor([&] { return !f.check.busy(); });
    require(f.c.dialogueMediaLinkStatus(copiedLine, copiedAudio).value("status") == "linked", "copy could not explicitly reconfirm relation");
    require(f.c.removeEpisode(f.c.currentEpisodeId()) && f.c.selectEpisode(episode), f.c.errorMessage());
    require(f.link() == saved, "copy confirmation changed original relation");
    f.c.retrySave(); waitFor([&] { return f.c.saveStatus() == "saved"; }); require(f.c.closeProject(), f.c.errorMessage());
    project::ProjectRepository repository; project::ProjectInfo source; QString error;
    require(repository.setLibraryRoot(QDir(root).filePath("library"), &error) && repository.openProject(f.path, &source, &error), error); repository.closeProject();
    for (int mode = 0; mode < 5; ++mode) {
        project::ProjectPackageContents contents; contents.storyAndScript = mode != 1; contents.creativeBible = mode != 2;
        contents.storyboard = mode != 3; contents.media = mode != 4;
        const auto package = QDir(root).filePath(QString::number(mode) + ".sfpackage"); project::ProjectInfo restored;
        require(project::ProjectPackageService::createPackage(source, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, QDir(root).filePath("library"), &restored, &error), error);
        require(f.c.openProject(restored.path), f.c.errorMessage());
        if (mode == 1) require(f.c.dialogueLines().isEmpty(), "excluded script leaked links");
        else if (mode == 0) require(f.link() == saved && f.status().value("status") == "linked", "full package lost association");
        else if (mode == 2) {
            require(f.status().value("status") == "needs_review" && f.link().value("input").toMap().value("characterId").toString().isEmpty(), "excluded bible identity leaked/reconfirmed");
            require(!QJsonDocument::fromVariant(f.c.dialogueLines()).toJson().contains(f.character.toUtf8()), "character leaked via relation snapshot");
        } else if (mode == 3) require(f.link().isEmpty(), "excluded storyboard leaked relation/cue");
        else require(f.link() == saved && f.status().value("status") == "needs_review", "missing media association lost or invisible");
        require(f.c.closeProject(), f.c.errorMessage());
    }
    std::cout << "PASS episode-copy confirmation reset and full/story/bible/storyboard/media package scope\n";
}
void migration(const QString& root)
{
    Fixture f(root);
    project::ProjectInfo source; source.id = f.c.currentProjectId(); source.path = f.path; source.name = "Saved media"; source.projectType = "series";
    require(f.c.closeProject(), f.c.errorMessage());
    db(f.database, [](auto& connection) {
        sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=28");
        sql(connection, "UPDATE dialogue_lines SET data_json=json_remove(data_json,'$.audioCandidates[0].mediaLink')");
    });
    // 尚未升级的作品也可导出筛选包；筛选不能把新字段写入旧版 JSON。
    const auto oldBytes = read(f.database); QString error; project::ProjectInfo restored;
    project::ProjectPackageContents contents; contents.storyboard = false;
    const auto package = QDir(root).filePath("legacy-no-storyboard.sfpackage");
    require(project::ProjectPackageService::createPackage(source, package, contents, &error)
        && project::ProjectPackageService::restorePackage(package, QDir(root).filePath("library"), &restored, &error), error);
    require(f.c.openProject(restored.path) && f.link().isEmpty() && f.c.closeProject() && read(f.database) == oldBytes,
        "filtered v28 package cannot migrate or changed source: " + f.c.errorMessage());
    require(f.c.openProject(f.path) && f.link().isEmpty() && f.c.closeProject(), f.c.errorMessage());
    require(!QDir(QDir(f.path).filePath("backups/migrations")).entryList({"before-schema-29-*.sqlite"}, QDir::Files).isEmpty(), "v28 backup missing");
    db(f.database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=28"); });
    const auto conflict = read(f.database); require(!f.c.openProject(f.path) && read(f.database) == conflict, "conflicting old link overwritten");
    db(f.database, [](auto& connection) {
        sql(connection, "UPDATE dialogue_lines SET data_json=json_remove(data_json,'$.audioCandidates[0].mediaLink')");
        sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].endFrame',0) WHERE json_array_length(json_extract(data_json,'$.audioCandidates'))>0");
    });
    const auto corrupt = read(f.database); require(!f.c.openProject(f.path) && read(f.database) == corrupt, "semantically invalid audio migrated");
    db(f.database, [](auto& connection) {
        sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].endFrame',12800) WHERE json_array_length(json_extract(data_json,'$.audioCandidates'))>0");
    });
    require(f.c.openProject(f.path), f.c.errorMessage()); f.inspect(); f.confirm(); require(f.c.closeProject(), f.c.errorMessage());
    db(f.database, [](auto& connection) { sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].mediaLink.cue.index','wrong') WHERE json_array_length(json_extract(data_json,'$.audioCandidates'))>0"); });
    const auto invalid = read(f.database); require(!f.c.openProject(f.path) && read(f.database) == invalid, "invalid saved cue loaded");
    std::cout << "PASS v28 real recording migration, backup, conflicting field and semantic/cue corruption leave originals intact\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("DialogueMediaLinkTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("settings"));
    try { workflow(root.filePath("workflow")); copiesAndPackages(root.filePath("packages")); migration(root.filePath("migration")); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
