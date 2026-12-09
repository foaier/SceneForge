#include "../src/media/speechgenerationcontroller.h"
#include "../src/media/dialoguecandidate.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QTimer>
#include <QUuid>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, const std::source_location location = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString()); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer clock; clock.start();
    while (!predicate() && clock.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(predicate(), "Async operation timed out");
}
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& c, const QString& statement) { QSqlQuery q(c); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& c, const QString& statement) { QSqlQuery q(c); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
QString id(const QVariantList& rows) { return rows.last().toMap().value("id").toString(); }
QVariantMap selection(project::ProjectController& c, const QString& actor, const QString& language = "中文", bool episode = true)
{ return c.voiceProfileSnapshot(actor, language, episode).value("effective").toMap().value("speechSelection").toMap(); }
QVariantMap audio(project::ProjectController& c, const QString& line, int index = 0)
{ return c.dialogueAudioSnapshot(line).value("candidates").toList()[index].toMap(); }
QString addLine(project::ProjectController& c, const QString& actor, const QString& language = "中文")
{
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", language == "English" ? "See you tomorrow." : "明天见。"}, {"language", language}, {"speakerKind", "character"},
        {"characterId", actor}, {"delivery", QVariantMap{}}}), c.errorMessage()); return id(c.dialogueLines());
}
QVariantMap generate(project::ProjectController& c, media::SpeechGenerationController& speech, const QString& line, const QString& voice, int rate)
{
    require(speech.prepare(line) && speech.generate(voice, rate, true), speech.message()); waitFor([&] { return !speech.busy(); });
    require(speech.previewReady() && speech.retain("声音候选"), speech.message()); waitFor([&] { return !speech.busy(); });
    require(speech.status() == "completed", speech.message()); return c.dialogueAudioSnapshot(line).value("candidates").toList().last().toMap();
}
void refresh(media::SpeechGenerationController& speech) { require(speech.refreshVoices(), speech.message()); waitFor([&] { return !speech.busy(); }); }
void verifyWorkflow(const QString& root, const platform::NativeSpeechVoice& voice)
{
    project::ProjectController c; media::SpeechGenerationController speech(&c);
    require(c.setLibraryRoot(root) && c.createProject("Role voices", {}, "series") && c.createBibleItem("character", "林岚", {}), c.errorMessage());
    const auto actor = id(c.bibleItems()), firstEpisode = c.currentEpisodeId(), path = c.currentProjectPath();
    const auto database = QDir(path).filePath("project.sqlite");
    refresh(speech); require(speech.saveDefaults(voice.id, 0), speech.message());
    const auto line = addLine(c, actor), english = addLine(c, actor, "English");
    require(c.createBibleItem("character", "另一人", {}), c.errorMessage());
    QString other;
    // 角色列表按名称排序，不能把列表尾项误当成刚创建的角色。
    for (const auto& item : c.bibleItems()) if (item.toMap().value("id") != actor) other = item.toMap().value("id").toString();
    require(!other.isEmpty() && other != actor, "Distinct actor fixture missing");
    const auto first = generate(c, speech, line, voice.id, -2);
    const auto firstId = first.value("id").toString();
    const auto originalPath = QDir(path).filePath(first.value("asset").toMap().value("relativePath").toString());
    const auto original = bytes(originalPath);
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), firstId, {{"status", "accepted"}}), c.errorMessage());
    const auto confirmation = c.dialogueVoiceSelectionSnapshot(line, firstId, false);
    require(!confirmation.isEmpty() && c.saveDialogueVoiceSelection(confirmation), c.errorMessage());
    require(!c.saveDialogueVoiceSelection(confirmation), "Old selection confirmation accepted");
    require(selection(c, actor).value("rate") == -2 && speech.preferredVoice(actor, "中文").value("available").toBool()
        && speech.preferredVoice(actor, "中文").value("sourceLabel").toString().contains("作品"), "Role preference not available");
    require(speech.preferredVoice(actor, "English").value("rate") == 0, "English selection inherited Chinese voice");
    require(selection(c, other).isEmpty(), "Different actor inherited role voice");
    require(!c.dialogueAudioSnapshot(english).value("input").toMap().contains("speechSelection"), "English input inherited Chinese selection");
    require(audio(c, line).value("stale").toBool() && audio(c, line).value("status") == "accepted" && bytes(originalPath) == original,
        "Preference rewrote adopted audio or failed to mark review");
    const auto selected = selection(c, actor);
    QString englishVoice = voice.id;
    for (const auto& item : speech.voices()) if (item.toMap().value("language") == "en-US") englishVoice = item.toMap().value("id").toString();
    const auto englishCandidate = generate(c, speech, english, englishVoice, 1);
    require(c.saveDialogueVoiceSelection(c.dialogueVoiceSelectionSnapshot(english, englishCandidate.value("id").toString(), false))
        && selection(c, actor, "english").value("voiceId") == englishVoice && selection(c, actor, "English").value("rate") == 1
        && selection(c, actor) == selected, "Explicit English selection changed Chinese role voice");
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(actor, "中文", false), {{"traits", "温暖"}}) && selection(c, actor) == selected, c.errorMessage());
    const auto preferred = speech.preferredVoice(actor, "中文");
    const auto second = generate(c, speech, line, preferred.value("voiceId").toString(), preferred.value("rate").toInt());
    require(second.value("generation").toMap().value("rate") == -2
        && second.value("inputSnapshot").toMap().value("speechSelection").toMap() == selected && !second.value("stale").toBool()
        && second.value("voiceSelectionStatus") == "matching", "Next generation ignored selection");
    const auto temporary = generate(c, speech, line, voice.id, 3);
    require(selection(c, actor) == selected && speech.defaultRate() == 0, "Temporary override changed saved defaults");
    require(temporary.value("voiceSelectionStatus") == "different" && !temporary.value("stale").toBool(), "Actual parameter difference not separated from stale input");
    project::DialogueAudioDraft decoded;
    QString decodeError;
    require(media::decodeDialogueCandidate(temporary, &decoded, &decodeError) && decoded.generation == temporary.value("generation").toMap(), decodeError);
    auto unknownField = temporary; unknownField.insert("unexpectedRecordField", true);
    require(!media::decodeDialogueCandidate(unknownField, &decoded, &decodeError), "Candidate adapter silently ignored unknown record fields");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), temporary.value("id").toString(), {{"status", "accepted"}}), c.errorMessage());
    bool reportedDifference = false;
    for (const auto& item : c.dialogueAudioReview("中文").value("findings").toList())
        if (item.toMap().value("rule") == "voice_selection_difference") reportedDifference = true;
    require(reportedDifference && bytes(originalPath) == original, "Accepted voice difference not reported or old audio rewritten");
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), firstId, {{"status", "accepted"}}), c.errorMessage());
    std::atomic_bool cancelled(false);
    const auto imported = media::importDialogueRecording(path, originalPath, cancelled);
    require(imported.success && c.appendDialogueRecording(c.dialogueAudioSnapshot(line), imported.asset, imported.format, "Imported fixture", "Unknown source", "unknown", {}), c.errorMessage());
    require(audio(c, line, 3).value("voiceSelectionStatus") == "unknown", "Imported voice identity incorrectly inferred");
    require(c.saveDialogueVoiceSelection(c.dialogueVoiceSelectionSnapshot(line, temporary.value("id").toString(), true)), c.errorMessage());
    require(selection(c, actor).value("rate") == 3 && speech.preferredVoice(actor, "中文").value("sourceLabel").toString().contains("本集"), "Episode override missing");
    require(c.createEpisode("第二集"), c.errorMessage()); const auto otherEpisode = c.currentEpisodeId();
    require(selection(c, actor).value("rate") == -2 && c.selectEpisode(firstEpisode), c.errorMessage());
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(actor, "中文", true), {{"traits", "本集要求"}}) && selection(c, actor).value("rate") == 3, c.errorMessage());
    require(c.duplicateEpisode(firstEpisode) && selection(c, actor).value("rate") == 3, c.errorMessage());
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(firstEpisode), c.errorMessage());
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(actor, "中文", true), {}, true) && selection(c, actor) == selected, c.errorMessage());
    require(c.clearVoiceSelection(c.voiceProfileSnapshot(actor, "中文", true)) && selection(c, actor).isEmpty()
        && speech.preferredVoice(actor, "中文").value("rate") == 0, "Episode clear failed to override inherited selection");
    require(c.selectEpisode(otherEpisode) && selection(c, actor) == selected && c.selectEpisode(firstEpisode), c.errorMessage());
    // 不允许合并时把一侧的实际声音选择静默套用到另一侧。
    const auto structure = c.storyStructureSnapshot();
    require(!c.applyStoryStructure(structure, "merge_episode", firstEpisode, {}) && c.storyStructureSnapshot() == structure, "Different voice selections merged");
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(actor, "中文", true), {}, true), c.errorMessage());
    const auto before = c.voiceProfiles();
    db(database, [](auto& connection) { sql(connection, "CREATE TRIGGER deny_selection BEFORE INSERT ON voice_profiles BEGIN SELECT RAISE(ABORT,'blocked'); END"); });
    require(!c.clearVoiceSelection(c.voiceProfileSnapshot(actor, "中文", false)) && c.voiceProfiles() == before, "Save failure mutated profiles");
    db(database, [](auto& connection) { sql(connection, "DROP TRIGGER deny_selection"); });
    require(c.setBibleItemCertaintyStatus(actor, "immutable") && !c.clearVoiceSelection(c.voiceProfileSnapshot(actor, "中文", false)), "Immutable role edited");
    require(c.setBibleItemCertaintyStatus(actor, "confirmed"), c.errorMessage());
    auto oldConfirmation = c.dialogueVoiceSelectionSnapshot(line, firstId, false);
    QVariantMap fields{{"text", "新的台词"}, {"language", "English"}, {"speakerKind", "character"}, {"characterId", actor}, {"delivery", QVariantMap{}}};
    require(c.saveDialogueLine(c.dialogueLineSnapshot(line), fields) && !c.saveDialogueVoiceSelection(oldConfirmation)
        && c.dialogueVoiceSelectionSnapshot(line, firstId, false).isEmpty(), "Candidate from previous language reused");
    fields["language"] = "中文"; fields["characterId"] = other;
    require(c.saveDialogueLine(c.dialogueLineSnapshot(line), fields) && c.dialogueVoiceSelectionSnapshot(line, firstId, false).isEmpty(), "Candidate from different actor reused");
    fields["characterId"] = actor; require(c.saveDialogueLine(c.dialogueLineSnapshot(line), fields), c.errorMessage());
    c.retrySave(); waitFor([&] { return c.saveStatus() == "saved"; });
    require(c.closeProject() && c.openProject(path) && c.selectEpisode(firstEpisode) && selection(c, actor) == selected, c.errorMessage());
    require(c.closeProject(), c.errorMessage());
    // 合法持久记录中声音身份已不匹配本机时，应显示不可用，不能回退默认。
    db(database, [](auto& connection) { sql(connection, "UPDATE voice_profiles SET settings_json=json_set(settings_json,'$.speechSelection.voiceName','Removed identity') WHERE episode_id IS NULL"); });
    require(c.openProject(path) && c.selectEpisode(firstEpisode), c.errorMessage());
    const auto missing = speech.preferredVoice(actor, "中文");
    require(!missing.value("available").toBool() && missing.value("voiceName") == "Removed identity" && missing.value("rate") == -2, "Missing identity silently fell back");
    require(c.saveDialogueVoiceSelection(c.dialogueVoiceSelectionSnapshot(line, firstId, false)), c.errorMessage());
    require(c.closeProject(), c.errorMessage());
    project::ProjectRepository repository; project::ProjectInfo info; QString error;
    require(repository.setLibraryRoot(root, &error) && repository.openProject(path, &info, &error), error); repository.closeProject();
    for (int mode = 0; mode < 4; ++mode) {
        project::ProjectPackageContents contents; contents.creativeBible = mode != 1; contents.storyAndScript = mode != 2; contents.media = mode != 3;
        project::ProjectInfo restored; const auto package = QDir(root).filePath(QString("selection-%1.sfpackage").arg(mode));
        require(project::ProjectPackageService::createPackage(info, package, contents, &error)
            && project::ProjectPackageService::restorePackage(package, root, &restored, &error) && c.openProject(restored.path), error + c.errorMessage());
        if (mode == 2) require(c.dialogueLines().isEmpty(), "Excluded story retained dialogue");
        else {
            const auto restoredAudio = audio(c, line, 1);
            require(restoredAudio.value("inputSnapshot").toMap().contains("speechSelection") == (mode != 1), "Package selection scope leaked/lost");
            require(restoredAudio.value("fileMissing").toBool() == (mode == 3), "Package media scope lost");
        }
        require(mode == 1 ? c.voiceProfiles().isEmpty() : !c.voiceProfiles().isEmpty(), "Package profile scope lost");
        require(c.closeProject(), c.errorMessage());
    }
    std::cout << "PASS real generation-to-role selection, next generation, scopes/languages/actors, stale audio, no fallback, atomic saves, immutable/stale windows, reopen/duplicate/merge/packages\n";
}
void verifyMigration(const QString& root, const platform::NativeSpeechVoice& voice)
{
    project::ProjectController c; media::SpeechGenerationController speech(&c);
    require(c.setLibraryRoot(root) && c.createProject("Selection migration", {}, "series") && c.createBibleItem("character", "Actor", {}), c.errorMessage());
    const auto actor = id(c.bibleItems()), line = addLine(c, actor), path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    require(c.saveVoiceProfile(c.voiceProfileSnapshot(actor, "中文", false), {{"traits", "Old voice requirements"}}), c.errorMessage());
    refresh(speech); const auto first = generate(c, speech, line, voice.id, 0);
    require(c.closeProject(), c.errorMessage()); QString profile, dialogue;
    db(database, [&](auto& connection) {
        profile = scalar(connection, "SELECT settings_json FROM voice_profiles"); dialogue = scalar(connection, "SELECT data_json FROM dialogue_lines"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=31");
    });
    require(c.openProject(path) && c.closeProject(), c.errorMessage());
    db(database, [&](auto& connection) { require(scalar(connection, "PRAGMA user_version") == "64"
        && scalar(connection, "SELECT settings_json FROM voice_profiles") == profile && scalar(connection, "SELECT data_json FROM dialogue_lines") == dialogue, "Migration changed legacy JSON"); });
    require(!QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-32-*.sqlite"}, QDir::Files).isEmpty(), "v31 backup missing");
    // 不能先更新版本号、随后才发现对白语义损坏，迁移检查须涵盖关联输入。
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=31"); sql(connection, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.text','')"); });
    auto before = bytes(database); require(!c.openProject(path) && bytes(database) == before, "Invalid dialogue semantics advanced schema version");
    db(database, [&](auto& connection) { QSqlQuery q(connection); q.prepare("UPDATE dialogue_lines SET data_json=?"); q.addBindValue(dialogue); require(q.exec(), q.lastError().text()); });
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=31"); sql(connection, "UPDATE voice_profiles SET settings_json=json_set(settings_json,'$.speechSelection',json('{}'))"); });
    before = bytes(database); require(!c.openProject(path) && bytes(database) == before, "Invalid selection migrated/rewrote database");
    db(database, [&](auto& connection) { QSqlQuery q(connection); q.prepare("UPDATE voice_profiles SET settings_json=?"); q.addBindValue(profile); require(q.exec(), q.lastError().text()); });
    require(c.openProject(path) && c.saveDialogueVoiceSelection(c.dialogueVoiceSelectionSnapshot(line, first.value("id").toString(), false)) && c.closeProject(), c.errorMessage());
    db(database, [](auto& connection) { sql(connection, "DROP TABLE IF EXISTS edit_sequence_history"); sql(connection, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(connection, "DROP TABLE IF EXISTS subtitle_tracks"); sql(connection, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(connection, "PRAGMA user_version=31"); });
    before = bytes(database); require(!c.openProject(path) && bytes(database) == before, "v31 accepted future selection data");
    std::cout << "PASS v31-to-v32 backup/unchanged old JSON including real generation, malformed and future-field rollback\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir root;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("VoiceSelectionTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, root.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, root.filePath("system-settings"));
    std::atomic_bool stop(false); const auto voices = platform::installedNativeSpeechVoices(stop);
    if (voices.voices.isEmpty()) { std::cerr << "SKIP no supported installed Windows voice\n"; return 77; }
    auto voice = voices.voices.first(); for (const auto& v : voices.voices) if (v.language == "zh-CN") voice = v;
    try { verifyWorkflow(root.path(), voice); verifyMigration(root.path(), voice); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
