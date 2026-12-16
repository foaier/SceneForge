#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <functional>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::project;
using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
QString id(const QVariantList& list, qsizetype index = 0) { return list.at(index).toMap().value("id").toString(); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer deadline; deadline.start();
    while (!predicate() && deadline.elapsed() < 10000) {
        QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec();
    }
    require(predicate(), "Asynchronous operation did not finish");
}
void save(ProjectController& c) { c.retrySave(); waitFor([&] { return c.saveStatus() == "saved"; }); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& connection, const QString& statement)
{ QSqlQuery q(connection); require(q.exec(statement), q.lastError().text()); }
QVariantMap lineValues(const QString& text, const QString& language = "中文", const QString& character = {})
{
    return {{"text", text}, {"language", language}, {"speakerKind", character.isEmpty() ? "narration" : "character"},
        {"characterId", character}, {"delivery", QVariantMap{}}};
}
QVariantList candidates(ProjectController& c, const QString& line) { return c.dialogueAudioSnapshot(line).value("candidates").toList(); }
bool hasRule(const QVariantMap& report, const QString& rule)
{
    for (const auto& value : report.value("findings").toList()) if (value.toMap().value("rule") == rule) return true;
    return false;
}
QString imported(ProjectController& c, DialogueAudioController& audio, const QString& line, const QString& file)
{
    require(audio.importRecording(line, QUrl::fromLocalFile(file), "Original recording", "本人测试录音", "unknown", {}), audio.message());
    require(c.audioIoBusy(), "Missing audio I/O guard");
    waitFor([&] { return !audio.busy(); });
    require(audio.status() == "completed" && !c.audioIoBusy(), audio.message());
    return id(candidates(c, line), candidates(c, line).size() - 1);
}

void verifyCandidatesAndPlayback()
{
    QTemporaryDir root;
    const auto file = root.filePath("recording.wav"); require(writeSilentWave(file), "Fixture failed");
    const auto source = bytes(file);
    ProjectController c; DialogueAudioController audio(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Audio candidates", {}, "series")
        && c.createBibleItem("character", "Actor", {}) && c.createScene(), c.errorMessage());
    const auto character = id(c.bibleItems()), scene = id(c.scenes());
    require(c.createShot(scene) && c.saveDialogueLine(c.newDialogueSnapshot(), lineValues("First", "中文", character))
        && c.saveDialogueLine(c.newDialogueSnapshot(), lineValues("Second")), c.errorMessage());
    const auto first = id(c.dialogueLines()), second = id(c.dialogueLines(), 1), shot = id(c.shots());
    const auto firstCandidate = imported(c, audio, first, file);
    const auto firstView = candidates(c, first).first().toMap();
    const auto firstPath = QDir(c.currentProjectPath()).filePath(firstView.value("asset").toMap().value("relativePath").toString());
    require(bytes(firstPath) == source && bytes(file) == source, "Import changed recording");
    const auto secondCandidate = imported(c, audio, first, file);
    const auto secondBefore = c.dialogueLineSnapshot(second);
    auto baseline = c.dialogueAudioSnapshot(first);
    require(c.editDialogueAudio(baseline, firstCandidate, {{"status", "accepted"}, {"clipStartSeconds", 0.1},
        {"clipEndSeconds", 0.5}, {"placementSeconds", 2.375}, {"shotId", shot}}), c.errorMessage());
    auto edited = candidates(c, first).first().toMap();
    require(edited.value("firstFrame").toLongLong() == 1600 && edited.value("endFrame").toLongLong() == 8000
        && edited.value("placementMilliseconds").toLongLong() == 2375 && c.dialogueLineSnapshot(second) == secondBefore, "Edit changed wrong range or dialogue");
    require(!c.editDialogueAudio(baseline, secondCandidate, {{"status", "accepted"}}), "Stale baseline accepted");
    require(!c.editDialogueAudio(c.dialogueAudioSnapshot(first), firstCandidate, {{"clipEndSeconds", 0.05}}), "Backwards range accepted");
    require(!c.editDialogueAudio(c.dialogueAudioSnapshot(first), firstCandidate, {{"rightsStatus", "authorized"}}), "Missing rights evidence accepted");
    require(!c.editDialogueAudio(c.dialogueAudioSnapshot(first), firstCandidate, {{"rightsStatus", "unusable"}}), "Unusable accepted candidate allowed");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(first), secondCandidate, {{"status", "accepted"}}), c.errorMessage());
    require(candidates(c, first).first().toMap().value("status") == "candidate", "Multiple accepted audio candidates");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(first), secondCandidate, {{"status", "rejected"}})
        && c.editDialogueAudio(c.dialogueAudioSnapshot(first), secondCandidate, {{"status", "candidate"}})
        && c.editDialogueAudio(c.dialogueAudioSnapshot(first), firstCandidate, {{"status", "accepted"}}), c.errorMessage());
    require(c.saveDialogueLine(c.newDialogueSnapshot({}, {}, first), lineValues("English line", "English", character)), c.errorMessage());
    const auto translated = id(c.dialogueLines(), c.dialogueLines().size() - 1);
    require(candidates(c, translated).isEmpty(), "Translation inherited original audio");
    const QVariantMap fitSettings{{"purpose", "natural"}, {"characterLimit", 80}, {"targetDurationMilliseconds", 0}};
    auto fit = c.dialogueTranslationFit(c.dialogueLineSnapshot(translated), "English line", fitSettings);
    require(fit.value("valid").toBool() && fit.value("referenceMilliseconds").toLongLong() == 400
        && fit.value("recordedMilliseconds").toLongLong() == 0, "Translation did not use accepted source trim duration");
    const auto translatedAudio = imported(c, audio, translated, file);
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(translated), translatedAudio, {{"status", "accepted"}}), c.errorMessage());
    fit = c.dialogueTranslationFit(c.dialogueLineSnapshot(translated), "English line", fitSettings);
    require(fit.value("recordedMilliseconds").toLongLong() == 800 && fit.value("recordingOverTarget").toBool(),
        "Actual translated recording overrun was not reported");
    fit = c.dialogueTranslationFit(c.dialogueLineSnapshot(translated), "Edited translation", fitSettings);
    require(fit.value("recordingNeedsReview").toBool(), "Unsaved translated text did not mark the old recording for review");
    require(c.removeDialogueAudio(c.dialogueAudioSnapshot(translated), translatedAudio), c.errorMessage());
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", false), {{"traits", "Low voice"}}), c.errorMessage());
    require(candidates(c, first).first().toMap().value("stale").toBool() && QFileInfo::exists(firstPath), "Voice change did not preserve stale audio");
    require(c.saveDialogueLine(c.dialogueLineSnapshot(first), lineValues("Changed", "中文", character)), c.errorMessage());
    require(candidates(c, first).last().toMap().value("stale").toBool(), "Text change not stale");
    const auto otherCandidate = imported(c, audio, second, file);
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(second), otherCandidate, {{"status", "accepted"}}), c.errorMessage());
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(second), otherCandidate, {{"shotId", shot}, {"placementSeconds", 2.5}}), c.errorMessage());
    const auto shotBaseline = c.shots().first().toMap();
    auto design = shotBaseline.value("design").toMap(); design.insert("durationSeconds", 1.0);
    require(c.updateShotDesign(c.currentProjectId(), c.currentEpisodeId(), shotBaseline, {}, design), c.errorMessage());
    auto report = c.dialogueAudioReview("中文");
    require(report.value("lineCount").toInt() == 2 && report.value("acceptedCount").toInt() == 2
        && hasRule(report, "overlap") && hasRule(report, "planned_duration") && hasRule(report, "stale_audio")
        && hasRule(report, "rights_pending") && report.value("pendingChecks").toList().size() == 4, "Audio review missed risks or falsely completed pending checks");
    report = c.dialogueAudioReview("english");
    require(report.value("lineCount").toInt() == 1 && hasRule(report, "missing_audio") && !hasRule(report, "overlap"), "Language review mixed original and translation");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(second), otherCandidate, {{"placementSeconds", 2.775}}), c.errorMessage());
    require(!hasRule(c.dialogueAudioReview("中文"), "overlap"), "Adjacent audio wrongly overlaps");
    require(audio.preview(first, firstCandidate), audio.message());
    waitFor([&] { return !audio.busy(); });
    require(audio.status() == "completed", "Device preview failed: " + audio.message());
    require(audio.previewWhole(first, firstCandidate), audio.message());
    waitFor([&] { return audio.status() == "playing" || !audio.busy(); });
    require(audio.status() == "playing", audio.message()); audio.cancel();
    require(!audio.busy() && audio.status() == "cancelled", "Playback did not stop");
    require(audio.previewSequence("中文"), audio.message());
    waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
    require(!audio.previewSequence("English"), "Missing English audio silently omitted");
    require(c.removeDialogueAudio(c.dialogueAudioSnapshot(first), secondCandidate), c.errorMessage());
    require(candidates(c, first).size() == 1 && QFileInfo::exists(firstPath), "Remove damaged retained candidate");
    const auto projectPath = c.currentProjectPath(); const auto before = c.dialogueLines();
    require(c.closeProject() && c.openProject(projectPath) && c.dialogueLines() == before, c.errorMessage());
    std::cout << "PASS candidates, ranges, rights, stale context, languages, actual silent device playback/stop/sequence, reopen\n";
}

void verifyFailuresAndMigration()
{
    QTemporaryDir root; const auto file = root.filePath("input.wav"); require(writeSilentWave(file), "Fixture failed");
    ProjectController c; DialogueAudioController audio(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Audio failures", {})
        && c.saveDialogueLine(c.newDialogueSnapshot(), lineValues("Narration")), c.errorMessage());
    const auto line = id(c.dialogueLines()), projectPath = c.currentProjectPath(), database = QDir(projectPath).filePath("project.sqlite");
    const auto before = c.dialogueLines();
    const auto invalidFile = root.filePath("broken.wav");
    { QFile broken(invalidFile); require(broken.open(QIODevice::WriteOnly) && broken.write("not PCM") == 7, "Fixture write failed"); }
    require(audio.importRecording(line, QUrl::fromLocalFile(invalidFile), "Broken", "Self", "unknown", {}), audio.message());
    waitFor([&] { return !audio.busy(); });
    require(audio.status() == "failed" && c.dialogueLines() == before && bytes(invalidFile) == "not PCM", "Invalid audio changed source or dialogue");
    require(audio.importRecording(line, QUrl::fromLocalFile(file), "Cancelled", "Self", "unknown", {}), audio.message());
    require(!c.closeProject(), "Project closed during import"); audio.cancel();
    waitFor([&] { return !audio.busy(); });
    require(audio.status() == "cancelled" && c.dialogueLines() == before, "Cancelled import committed");
    db(database, [](auto& connection) { sql(connection, "CREATE TRIGGER deny_audio BEFORE INSERT ON dialogue_lines BEGIN SELECT RAISE(ABORT,'controlled audio failure'); END"); });
    require(audio.importRecording(line, QUrl::fromLocalFile(file), "Failed", "Self", "unknown", {}), audio.message());
    waitFor([&] { return !audio.busy(); });
    require(audio.status() == "failed" && c.dialogueLines() == before, "Failed save modified dialogue");
    const auto audioDirectory = QDir(projectPath).filePath("media/originals/dialogue-audio");
    require(QDir(audioDirectory).entryList({"*.wav"}, QDir::Files).isEmpty(), "Failed/cancelled import left unregistered audio");
    db(database, [](auto& connection) { sql(connection, "DROP TRIGGER deny_audio"); });
    const auto candidate = imported(c, audio, line, file);
    auto snapshot = c.dialogueAudioSnapshot(line);
    auto view = candidates(c, line).first().toMap();
    const auto stored = QDir(projectPath).filePath(view.value("asset").toMap().value("relativePath").toString());
    { QFile f(stored); require(f.open(QIODevice::ReadWrite) && f.seek(100) && f.write("x", 1) == 1, "Could not mutate fixture"); }
    require(audio.preview(line, candidate), audio.message()); waitFor([&] { return !audio.busy(); });
    require(audio.status() == "failed" && audio.message().contains("不一致"), "Same-size tampering accepted");
    require(QFile::remove(stored), "Could not remove fixture");
    require(candidates(c, line).first().toMap().value("fileMissing").toBool(), "Missing file not visible");
    require(!c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate, {{"status", "accepted"}}), "Missing recording accepted");
    require(!c.removeDialogueAudio(snapshot, candidate), "Old file baseline removed candidate");
    require(c.removeDialogueAudio(c.dialogueAudioSnapshot(line), candidate) && c.closeProject(), c.errorMessage());
    db(database, [](auto& connection) {
        sql(connection, "DROP TABLE IF EXISTS voice_authorizations"); sql(connection, "DROP TABLE sound_cues");
        sql(connection, "UPDATE dialogue_lines SET data_json=json_remove(data_json,'$.audioCandidates')");
        sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=25");
    });
    db(database, [](auto& connection) { sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.delivery.tone',5)"); });
    const auto brokenOldSchema = bytes(database);
    require(!c.openProject(projectPath) && bytes(database) == brokenOldSchema, "Malformed v25 dialogue was upgraded before validation");
    db(database, [](auto& connection) { sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.delivery',json('{}'))"); });
    require(c.openProject(projectPath) && candidates(c, line).isEmpty() && c.closeProject(), c.errorMessage());
    const auto backups = QDir(QDir(projectPath).filePath("backups/migrations")).entryList({"before-schema-26-*.sqlite"}, QDir::Files);
    require(!backups.isEmpty(), "Audio migration backup missing");
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=25"); });
    const auto databaseBytes = bytes(database);
    require(!c.openProject(projectPath) && bytes(database) == databaseBytes, "Conflicting migration overwritten");
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=29"); });
    require(c.openProject(projectPath), c.errorMessage());
    imported(c, audio, line, file);
    require(c.closeProject(), c.errorMessage());
    db(database, [](auto& connection) { sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].firstFrame',-1)"); });
    const auto corrupt = bytes(database);
    require(!c.openProject(projectPath) && bytes(database) == corrupt, "Corrupt audio accepted or overwritten");
    std::cout << "PASS cancellation, I/O guard, failed transaction cleanup, SHA tampering, missing media, schema 25 migration/conflict/corruption\n";
}

void verifyCopyAndPackages()
{
    QTemporaryDir root; const auto file = root.filePath("input.wav"); require(writeSilentWave(file), "Fixture failed");
    ProjectController c; DialogueAudioController audio(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Audio packages", {}, "series")
        && c.createBibleItem("character", "Actor", {}) && c.createScene(), c.errorMessage());
    const auto character = id(c.bibleItems());
    require(c.createShot(id(c.scenes())) && c.saveVoiceProfile(c.voiceProfileSnapshot(character, "中文", false), {{"traits", "Private voice"}})
        && c.saveDialogueLine(c.newDialogueSnapshot(), lineValues("Original line", "中文", character)), c.errorMessage());
    const auto line = id(c.dialogueLines()), originalEpisode = c.currentEpisodeId(), shot = id(c.shots());
    const auto candidate = imported(c, audio, line, file);
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate, {{"status", "accepted"}, {"shotId", shot}})
        && c.duplicateEpisode(originalEpisode), c.errorMessage()); save(c);
    auto copied = candidates(c, id(c.dialogueLines())).first().toMap();
    require(copied.value("id") != candidate && copied.value("shotId") == id(c.shots())
        && copied.value("status") == "candidate", "Copy reused identity/accepted status/wrong shot");
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(originalEpisode), c.errorMessage()); save(c);
    const auto projectPath = c.currentProjectPath(); require(c.closeProject(), c.errorMessage());
    ProjectRepository repository; QString error; ProjectInfo source;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(projectPath, &source, &error), error); repository.closeProject();
    for (int mode = 0; mode < 5; ++mode) {
        ProjectPackageContents contents;
        contents.storyAndScript = mode != 1; contents.creativeBible = mode != 2;
        contents.storyboard = mode != 3; contents.media = mode != 4;
        const auto package = root.filePath(QString::number(mode) + ".sfpackage"); ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
        require(c.openProject(restored.path), c.errorMessage());
        const auto files = QDir(QDir(restored.path).filePath("media/originals/dialogue-audio")).entryList({"*.wav"}, QDir::Files);
        if (mode == 1) require(c.dialogueLines().isEmpty() && files.isEmpty(), "Excluded script leaked audio");
        else {
            const auto restoredAudio = candidates(c, id(c.dialogueLines())).first().toMap();
            require(restoredAudio.value("fileMissing").toBool() == (mode == 4), "Package media missing state incorrect");
            if (mode == 2) require(!QJsonDocument::fromVariant(c.dialogueLines()).toJson().contains("Private voice"), "Excluded voice leaked through audio snapshot");
            if (mode == 3) require(restoredAudio.value("shotId").toString().isEmpty(), "Excluded shot leaked through audio");
        }
        require(c.closeProject(), c.errorMessage());
    }
    std::cout << "PASS audio copy identity/shot remap and full/excluded-script/bible/storyboard/media package roundtrips\n";
}
} // 匿名命名空间
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("DialogueAudioTests");
    try { verifyCandidatesAndPlayback(); verifyFailuresAndMigration(); verifyCopyAndPackages(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
