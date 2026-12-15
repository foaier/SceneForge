#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <functional>
#include <iostream>
#include <stdexcept>
#include <source_location>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& text, std::source_location location = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(location.line()) + ": " + text).toStdString()); }
void waitFor(const std::function<bool()>& ready)
{
    QElapsedTimer timer; timer.start();
    while (!ready() && timer.elapsed() < 10000) { QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec(); }
    require(ready(), "background timeout");
}
void save(ProjectController& c) { c.retrySave(); waitFor([&] { return c.saveStatus() == "saved"; }); }
QString id(const QVariantList& list, qsizetype index = 0) { return list[index].toMap().value("id").toString(); }
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& c, const QString& text) { QSqlQuery q(c); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& c, const QString& text) { QSqlQuery q(c); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
QVariantMap lineValues(const QString& text, const QString& language, const QString& character = {})
{ return {{"text", text}, {"language", language}, {"speakerKind", character.isEmpty() ? "narration" : "character"}, {"characterId", character}, {"delivery", QVariantMap{}}}; }
QString addLine(ProjectController& c, const QString& language, const QString& block = {}, const QString& version = {}, const QString& character = {})
{
    require(c.saveDialogueLine(c.newDialogueSnapshot(block, version), lineValues("Source subtitle dialogue", language, character)), c.errorMessage());
    return id(c.dialogueLines(), c.dialogueLines().size() - 1);
}
QString recording(ProjectController& c, media::DialogueAudioController& audio, const QString& line, const QString& path, const QString& shot = {})
{
    require(audio.importRecording(line, QUrl::fromLocalFile(path), "录音", "自有测试素材", "authorized", "自行制作的静音样例"), audio.message());
    waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
    const auto take = id(c.dialogueAudioSnapshot(line).value("candidates").toList());
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), take, {{"status", "accepted"}, {"placementSeconds", 2}, {"shotId", shot}}), c.errorMessage());
    return take;
}
QVariantMap segment(ProjectController& c, qsizetype track = 0, qsizetype index = 0)
{ return c.subtitleTracks()[track].toMap().value("segments").toList()[index].toMap(); }
QVariantMap fields(const QVariantMap& segment)
{ return {{"text", segment.value("text")}, {"startMilliseconds", segment.value("startMilliseconds")}, {"endMilliseconds", segment.value("endMilliseconds")}}; }
void verifyWorkflow()
{
    QTemporaryDir root;
    const auto wave = root.filePath("voice.wav"); require(writeSilentWave(wave), "wave"); const auto original = bytes(wave);
    ProjectController c; media::DialogueAudioController audio(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Subtitle editing", {}, "series"), c.errorMessage());
    const auto zh = addLine(c, "中文");
    require(!c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(zh)), "created subtitle without adopted recording");
    const auto take = recording(c, audio, zh, wave);
    const auto sourceBefore = c.dialogueAudioSnapshot(zh);
    require(c.createSubtitleFromDialogue(sourceBefore), c.errorMessage());
    require(!c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(zh)), "duplicate overwrote subtitle");
    const auto trackId = id(c.subtitleTracks()), segmentId = segment(c).value("id").toString();
    require(segment(c).value("status") == "needs_review" && segment(c).value("startMilliseconds") == 2000
        && segment(c).value("endMilliseconds") == 2800, "wrong generated timing/confirmation");
    auto baseline = c.subtitleTrackSnapshot(trackId); const auto revision = segment(c).value("revisionId");
    require(c.saveSubtitleSegment(baseline, segmentId, fields(segment(c)), true), c.errorMessage());
    require(segment(c).value("status") == "reviewed" && segment(c).value("revisionId") == revision, "review changed cue identity");
    require(!c.saveSubtitleSegment(baseline, segmentId, fields(segment(c)), true), "stale snapshot accepted");
    const auto en = addLine(c, "English"); recording(c, audio, en, wave);
    require(c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(en)), c.errorMessage());
    const auto englishBefore = c.subtitleTracks()[1];
    auto values = fields(segment(c)); values["text"] = QStringLiteral("不同的字幕文字"); values["startMilliseconds"] = 2100;
    require(c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, values), c.errorMessage());
    require(segment(c).value("id") == segmentId && segment(c).value("revisionId") != revision
        && segment(c).value("status") == "needs_review" && !segment(c).value("differences").toString().isEmpty(), "edit lost revision or risks");
    require(c.dialogueAudioSnapshot(zh) == sourceBefore && c.subtitleTracks()[1] == englishBefore, "edit changed original/language");
    const auto changed = segment(c);
    values["endMilliseconds"] = 100;
    require(!c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, values) && segment(c) == changed, "invalid time saved");
    values = fields(segment(c)); values["startMilliseconds"] = 0.5;
    require(!c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, values), "fractional milliseconds accepted");
    values = fields(segment(c)); values["text"] = "";
    require(!c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, values), "empty text saved");
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    const auto before = c.subtitleTracks();
    db(database, [](auto& connection) { sql(connection, "CREATE TRIGGER reject_subtitles BEFORE INSERT ON subtitle_tracks BEGIN SELECT RAISE(ABORT,'controlled failure'); END"); });
    require(!c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, fields(segment(c)), true) && c.subtitleTracks() == before, "failed save changed memory");
    db(database, [](auto& connection) { sql(connection, "DROP TRIGGER reject_subtitles"); });
    require(c.closeProject() && c.openProject(path) && c.subtitleTracks() == before, c.errorMessage());
    baseline = c.subtitleTrackSnapshot(trackId);
    require(c.saveDialogueLine(c.dialogueLineSnapshot(zh), lineValues("Changed dialogue", "中文")), c.errorMessage());
    require(!c.saveSubtitleSegment(baseline, segmentId, fields(segment(c)), true), "source changed while editor open");
    require(segment(c).value("text") == QStringLiteral("不同的字幕文字") && segment(c).value("status") == "needs_review", "source overwrote subtitle");
    require(c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, fields(segment(c)), true), c.errorMessage());
    require(segment(c).value("confirmedRevisionId") == segment(c).value("revisionId")
        && segment(c).value("status") == "needs_review" && !segment(c).value("differences").toString().isEmpty(), "subtitle confirmation hid stale audio");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(zh), take, {{"placementSeconds", 3}}), c.errorMessage());
    require(segment(c).value("status") == "needs_review", "audio movement not invalidated");
    require(c.removeDialogueLine(c.dialogueLineSnapshot(zh)), c.errorMessage());
    require(segment(c).value("currentSource").toMap().isEmpty() && !c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, fields(segment(c)), true), "missing source rebound");
    require(c.saveSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId, fields(segment(c))), c.errorMessage());
    require(c.removeSubtitleSegment(c.subtitleTrackSnapshot(trackId), segmentId) && c.subtitleTracks().size() == 1 && c.subtitleTracks()[0] == englishBefore, c.errorMessage());
    require(bytes(wave) == original, "changed input WAV");
    std::cout << "PASS creation, stable revisions, timing, confirmation, language isolation, stale editors, rollback, reopen, missing sources\n";
}
void verifySubtitleLengthPositionReview()
{
    QTemporaryDir root;
    ProjectController controller;
    require(controller.setLibraryRoot(root.path())
        && controller.createProject(QStringLiteral("Subtitle length review"), {}), controller.errorMessage());
    require(controller.createSubtitleTrack(QStringLiteral("中文")), controller.errorMessage());
    const QString trackId = id(controller.subtitleTracks());
    const QVariantMap baseline = controller.subtitleTrackSnapshot(trackId);
    const QString text(30, QChar(u'字'));
    require(controller.createSubtitleSegment(baseline, {{"text", text}, {"startMilliseconds", 0},
        {"endMilliseconds", 1100}, {"speakerLabel", QString{}}, {"kind", QStringLiteral("dialogue")}}),
        controller.errorMessage());
    const QVariantMap cue = segment(controller);
    require(cue.value(QStringLiteral("characterCount")).toInt() == 30
        && cue.value(QStringLiteral("suggestedCharacterLimit")).toInt() == 22
        && cue.value(QStringLiteral("overlengthStartCharacter")).toInt() == 23
        && cue.value(QStringLiteral("differences")).toString().contains(QStringLiteral("第 23 个字符起超出")),
        QStringLiteral("超长字幕没有显示建议长度、阅读速度和可定位的起始字符"));
    std::cout << "PASS subtitle readability review reports the estimated overlength position\n";
}
void verifyStructureAndPackages()
{
    QTemporaryDir root; const auto wave = root.filePath("voice.wav"); require(writeSilentWave(wave), "wave");
    ProjectController c; media::DialogueAudioController audio(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Subtitle structure", {}, "series")
        && c.createBibleItem("character", "Private actor", {}) && c.createScene() && c.createScene() && c.createShot(id(c.scenes(), 1)), c.errorMessage());
    const auto episode = c.currentEpisodeId(), scene = id(c.scenes(), 1), shot = id(c.shots()), character = id(c.bibleItems()), block = id(c.scriptBlocks());
    require(c.setShotScene(shot, scene) && c.setScriptBlockScene(block, scene), c.errorMessage());
    const auto line = addLine(c, "中文", block, {}, character); recording(c, audio, line, wave, shot);
    require(c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(line)), c.errorMessage());
    const auto originalTrack = c.subtitleTracks()[0].toMap(); const auto originalSegment = segment(c);
    require(c.duplicateEpisode(episode), c.errorMessage()); save(c);
    require(c.subtitleTracks().size() == 1 && id(c.subtitleTracks()) != originalTrack.value("id")
        && segment(c).value("id") != originalSegment.value("id") && segment(c).value("status") == "needs_review"
        && !segment(c).value("currentSource").toMap().isEmpty(), "copy failed to remap stable sources");
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(episode), c.errorMessage());
    require(c.applyStoryStructure(c.storyStructureSnapshot(), "split_episode", episode, scene), c.errorMessage());
    require(c.subtitleTracks().isEmpty(), "split left shot subtitle in old episode");
    require(c.selectEpisode(id(c.episodes(), 1)) && c.subtitleTracks().size() == 1 && id(c.subtitleTracks()) == originalTrack.value("id"), "split changed stable track identity");
    require(c.selectEpisode(episode) && c.applyStoryStructure(c.storyStructureSnapshot(), "merge_episode", episode, {}), c.errorMessage());
    require(c.subtitleTracks().size() == 1 && !segment(c).value("currentSource").toMap().isEmpty(), "merge lost subtitle source");
    require(c.createScriptVersion("English", "translation"), c.errorMessage());
    const auto version = c.scriptVersions().last().toMap();
    const auto translated = addLine(c, "English", id(version.value("blocks").toList()), version.value("id").toString(), character);
    recording(c, audio, translated, wave, shot);
    require(c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(translated)), c.errorMessage());
    save(c); const auto path = c.currentProjectPath(); require(c.closeProject(), c.errorMessage());
    ProjectRepository repository; ProjectInfo source; QString error;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &source, &error), error); repository.closeProject();
    for (int mode = 0; mode < 6; ++mode) {
        ProjectPackageContents contents;
        contents.storyAndScript = mode != 1; contents.creativeBible = mode != 2; contents.storyboard = mode != 3;
        contents.versions = mode != 4; contents.media = mode != 5;
        const auto package = root.filePath(QString::number(mode) + ".sfpackage"); ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error)
            && ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
        require(c.openProject(restored.path), c.errorMessage());
        require(c.subtitleTracks().size() == (mode == 1 ? 0 : mode == 4 ? 1 : 2), "package subtitle scope mismatch");
        if (mode == 2 || mode == 3) {
            for (const auto& track : c.subtitleTracks()) for (const auto& entry : track.toMap().value("segments").toList())
                require(entry.toMap().value("sourceSnapshot").toMap().isEmpty(), "package leaked excluded source snapshot");
            if (mode == 3) require(c.subtitleTracks()[0].toMap().value("positionUnresolved").toBool(), "package reinterpreted shot time as episode time");
        }
        if (mode >= 1 && mode <= 4) db(QDir(restored.path).filePath("project.sqlite"), [](auto& connection) {
            require(scalar(connection, "SELECT count(*) FROM content_history WHERE json_type(snapshot_json,'$.subtitleTracks') IS NOT NULL") == "0", "excluded subtitles leaked through history");
        });
        require(c.closeProject(), c.errorMessage());
    }
    std::cout << "PASS episode copy/split/merge, six package scopes and history privacy\n";
}
void verifyMigration()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Subtitle migration", {}), c.errorMessage());
    const auto wave = root.filePath("voice.wav"); require(writeSilentWave(wave), "wave");
    media::DialogueAudioController audio(&c);
    const auto line = addLine(c, "中文"), take = recording(c, audio, line, wave);
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), take, {{"mixSettings", QVariantMap{{"gain", .5}, {"muted", false}}}}), c.errorMessage());
    const auto originalAudio = c.dialogueAudioSnapshot(line);
    const auto path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite"); require(c.closeProject(), c.errorMessage());
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE edit_sequence_versions"); sql(connection, "DROP TABLE subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=34"); });
    require(c.openProject(path) && c.subtitleTracks().isEmpty() && c.dialogueAudioSnapshot(line) == originalAudio && c.closeProject(), c.errorMessage());
    const auto backups = QDir(QDir(path).filePath("backups/migrations")).entryInfoList({"before-schema-35-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing v34 backup");
    db(backups[0].absoluteFilePath(), [](auto& connection) { require(scalar(connection, "PRAGMA user_version") == "34" && !connection.tables().contains("subtitle_tracks"), "backup changed schema"); });
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE edit_sequence_versions"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=34"); });
    const auto original = bytes(database); require(!c.openProject(path) && bytes(database) == original, "conflicting future table mutated old database");
    db(database, [](auto& connection) { sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=35"); sql(connection, "INSERT INTO subtitle_tracks SELECT 'bad',episode_id,'{}' FROM episodes LIMIT 1"); });
    const auto corrupt = bytes(database); require(!c.openProject(path) && bytes(database) == corrupt, "corrupt subtitle accepted or changed");
    std::cout << "PASS migration backup, future-table conflict and corrupted-row rejection\n";
}
void verifyEpisodeTimeSplit()
{
    QTemporaryDir root; const auto wave = root.filePath("voice.wav"); require(writeSilentWave(wave), "wave");
    ProjectController c; media::DialogueAudioController audio(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Episode time split", {}, "series") && c.createScene() && c.createScene(), c.errorMessage());
    const auto episode = c.currentEpisodeId(), firstScene = id(c.scenes()), secondScene = id(c.scenes(), 1), firstBlock = id(c.scriptBlocks());
    require(c.updateScriptBlock(firstBlock, "dialogue", "Split source") && c.setScriptBlockScene(firstBlock, firstScene)
        && c.duplicateScriptBlock(firstBlock), c.errorMessage());
    const auto secondBlock = id(c.scriptBlocks(), 1);
    require(c.setScriptBlockScene(secondBlock, secondScene), c.errorMessage());
    const auto firstLine = addLine(c, "中文", firstBlock); recording(c, audio, firstLine, wave);
    require(c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(firstLine)), c.errorMessage());
    const auto secondLine = addLine(c, "中文", secondBlock), secondTake = recording(c, audio, secondLine, wave);
    require(c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(secondLine)), c.errorMessage());
    require(c.subtitleTracks().size() == 1 && c.subtitleTracks()[0].toMap().value("segments").toList().size() == 2
        && segment(c).value("differences").toString().contains(QStringLiteral("重叠")), "same-coordinate track/overlap missing");
    const auto trackId = id(c.subtitleTracks()), firstSegment = segment(c).value("id").toString(), secondSegment = segment(c, 0, 1).value("id").toString();
    require(c.applyStoryStructure(c.storyStructureSnapshot(), "split_episode", episode, secondScene), c.errorMessage());
    require(id(c.subtitleTracks()) == trackId && segment(c).value("id") == firstSegment
        && c.subtitleTracks()[0].toMap().value("segments").toList().size() == 1, "split removed stationary subtitle");
    require(c.selectEpisode(id(c.episodes(), 1)), c.errorMessage());
    require(id(c.subtitleTracks()) != trackId && segment(c).value("id") == secondSegment
        && c.subtitleTracks()[0].toMap().value("positionUnresolved").toBool(), "split reused track or changed cue identity/zero point");
    require(!c.saveSubtitleSegment(c.subtitleTrackSnapshot(id(c.subtitleTracks())), secondSegment, fields(segment(c)), true), "unresolved episode time confirmed");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(secondLine), secondTake, {{"placementSeconds", 1}}), c.errorMessage());
    const auto oldTrack = c.subtitleTracks()[0];
    require(c.createSubtitleFromDialogue(c.dialogueAudioSnapshot(secondLine)) && c.subtitleTracks().size() == 2 && c.subtitleTracks()[0] == oldTrack, "new position overwrote old subtitle or could not be rebuilt");
    const auto path = c.currentProjectPath(); require(c.closeProject() && c.openProject(path), c.errorMessage());
    require(c.selectEpisode(id(c.episodes(), 1)) && c.subtitleTracks().size() == 2, "split tracks not persisted");
    std::cout << "PASS episode-zero split, overlap, stable segments and explicit recreation after repositioning\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SubtitleTrackTests");
    try { verifyWorkflow(); verifySubtitleLengthPositionReview(); verifyStructureAndPackages(); verifyMigration(); verifyEpisodeTimeSplit(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
