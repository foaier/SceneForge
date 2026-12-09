#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/storystructureedit.h"
#include "../src/project/soundmixplan.h"
#include "../src/media/soundaudiocontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSqlError>
#include <QSqlQuery>
#include <QSettings>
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
    while (!predicate() && deadline.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(10, &loop, &QEventLoop::quit); loop.exec(); }
    require(predicate(), "Asynchronous operation timed out");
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
void sql(QSqlDatabase& connection, const QString& statement) { QSqlQuery q(connection); require(q.exec(statement), q.lastError().text()); }
QString createCue(ProjectController& c, const QString& category = "music", const QString& scene = {}, const QString& shot = {})
{
    require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "Test " + category}, {"category", category}, {"sceneId", scene}, {"shotId", shot},
        {"directions", QVariantMap{{"mood", "warm"}}}}), c.errorMessage());
    return id(c.soundCues(), c.soundCues().size() - 1);
}
QString imported(ProjectController& c, SoundAudioController& a, const QString& cue, const QString& file)
{
    require(a.importRecording(cue, QUrl::fromLocalFile(file), "Test original", "Owned test fixture", "authorized", "Self-created silence"), a.message());
    waitFor([&] { return !a.busy(); }); require(a.status() == "completed", a.message());
    const auto clips = c.soundCueSnapshot(cue).value("candidates").toList(); return id(clips, clips.size() - 1);
}
void candidatesAndMix()
{
    QTemporaryDir root; const auto file = root.filePath("sound.wav"); require(writeSilentWave(file), "fixture");
    const auto original = bytes(file);
    ProjectController c; SoundAudioController a(&c); DialogueAudioController d(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Sound mix", {}, "series"), c.errorMessage());
    const auto cue = createCue(c), first = imported(c, a, cue, file), second = imported(c, a, cue, file);
    auto snapshot = c.soundCueSnapshot(cue);
    require(c.editSoundCandidate(snapshot, first, {{"status", "accepted"}, {"firstFrame", 1600}, {"endFrame", 9600}}), c.errorMessage());
    require(!c.editSoundCandidate(snapshot, second, {{"status", "accepted"}}), "stale candidate accepted");
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), second, {{"status", "accepted"}}), c.errorMessage());
    auto clips = c.soundCueSnapshot(cue).value("candidates").toList();
    require(clips.first().toMap().value("status") == "candidate" && clips.last().toMap().value("status") == "accepted", "multiple accepted");
    require(!c.editSoundCandidate(c.soundCueSnapshot(cue), second, {{"rightsStatus", "unusable"}}), "unusable accepted");
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), second, {{"status", "rejected"}, {"rightsStatus", "unusable"}}), c.errorMessage());
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), first, {{"status", "accepted"}}), c.errorMessage());
    require(c.saveSoundCue(c.soundCueSnapshot(cue), {{"gain", .5}, {"startMilliseconds", 125}, {"directions", QVariantMap{{"mood", "tense"}}}}), c.errorMessage());
    require(c.soundCueSnapshot(cue).value("candidates").toList().first().toMap().value("stale").toBool(), "changed directions not stale");
    const auto before = c.soundCues(); require(!c.saveSoundCue(c.soundCueSnapshot(cue), {{"gain", -1}}) && c.soundCues() == before, "invalid gain changed state");
    require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "Test dialogue"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    const auto line = id(c.dialogueLines());
    require(!c.soundMixSnapshot("中文").value("ready").toBool(), "missing dialogue ignored");
    require(d.importRecording(line, QUrl::fromLocalFile(file), "Actor", "Self", "authorized", "Fixture"), d.message());
    waitFor([&] { return !d.busy(); }); require(d.status() == "completed", d.message());
    const auto voice = id(c.dialogueAudioSnapshot(line).value("candidates").toList());
    require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), voice, {{"status", "accepted"}}), c.errorMessage());
    auto plan = c.soundMixSnapshot("中文"); require(plan.value("ready").toBool() && plan.value("sources").toList().size() == 2, "mix sources");
    require(a.previewMix(plan), a.message()); waitFor([&] { return !a.busy(); });
    require(a.status() == "completed" && a.mixReport().value("silent").toBool()
        && a.mixReport().value("overlapMilliseconds").toInt() > 0, "mixed device preview failed: " + a.message());
    require(a.preview(cue, first), a.message()); waitFor([&] { return a.status() == "playing" || !a.busy(); });
    require(a.status() == "playing", a.message());
    require(d.preview(line, voice), d.message()); require(a.status() == "cancelled", "two controllers play simultaneously");
    d.cancel(); waitFor([&] { return !d.busy(); });
    require(c.saveSoundCue(c.soundCueSnapshot(cue), {{"muted", true}}), c.errorMessage());
    require(!a.previewMix(plan), "stale mix accepted");
    require(c.soundMixSnapshot("中文").value("sources").toList().size() == 1, "muted cue mixed");
    require(c.saveSoundCue(c.soundCueSnapshot(cue), {{"muted", false}, {"language", "English"}}), c.errorMessage());
    require(c.soundMixSnapshot("中文").value("sources").toList().size() == 1 && c.soundMixSnapshot("english").value("sources").toList().size() == 1, "languages mixed");
    const auto path = c.currentProjectPath(); const auto saved = c.soundCues();
    require(c.closeProject() && c.openProject(path) && c.soundCues() == saved && bytes(file) == original, "reopen/source mutation");
    std::cout << "PASS candidates, rights, ranges, stale guards, mixing, device output, playback exclusion, languages, reopen\n";
}
void failuresAndPackages()
{
    QTemporaryDir root; const auto file = root.filePath("sound.wav"); require(writeSilentWave(file), "fixture");
    ProjectController c; SoundAudioController a(&c);
    require(c.setLibraryRoot(root.path()) && c.createProject("Sound packages", {}, "series") && c.createScene(), c.errorMessage());
    const auto scene = id(c.scenes()); require(c.createShot(scene), c.errorMessage());
    const auto shot = id(c.shots()), episode = c.currentEpisodeId(), path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    const auto cue = createCue(c, "effect", scene, shot); const auto before = c.soundCueSnapshot(cue);
    require(a.importRecording(cue, QUrl::fromLocalFile(file), "Cancel", "Self", "unknown", {}), a.message());
    require(!c.closeProject(), "closed during I/O"); a.cancel(); waitFor([&] { return !a.busy(); });
    require(a.status() == "cancelled" && c.soundCueSnapshot(cue) == before, "cancel committed");
    db(database, [](auto& d) { sql(d, "CREATE TRIGGER deny_sound BEFORE INSERT ON sound_cues BEGIN SELECT RAISE(ABORT,'controlled sound failure'); END"); });
    require(a.importRecording(cue, QUrl::fromLocalFile(file), "Fail", "Self", "unknown", {}), a.message()); waitFor([&] { return !a.busy(); });
    require(a.status() == "failed" && c.soundCueSnapshot(cue) == before && QDir(QDir(path).filePath("media/originals/sound-audio")).entryList({"*.wav"}, QDir::Files).isEmpty(), "failed save leaked state/file");
    db(database, [](auto& d) { sql(d, "DROP TRIGGER deny_sound"); });
    const auto clip = imported(c, a, cue, file);
    require(c.editSoundCandidate(c.soundCueSnapshot(cue), clip, {{"status", "accepted"}}) && c.duplicateEpisode(episode), c.errorMessage()); save(c);
    auto copy = c.soundCueSnapshot(id(c.soundCues()));
    require(copy.value("cue").toMap().value("id") != cue && copy.value("cue").toMap().value("shotId") == id(c.shots())
        && copy.value("candidates").toList().first().toMap().value("id") != clip
        && copy.value("candidates").toList().first().toMap().value("status") == "candidate", "copy identity/target/status");
    require(c.removeEpisode(c.currentEpisodeId()) && c.selectEpisode(episode), c.errorMessage()); save(c);
    require(c.closeProject(), c.errorMessage());
    ProjectRepository repository; ProjectInfo source; QString error;
    require(repository.setLibraryRoot(root.path(), &error) && repository.openProject(path, &source, &error), error);
    ProjectDraft draft; require(repository.loadDraft(&draft, &error), error); repository.closeProject();
    require(draft.soundCues.size() == 1, "sound data lost");
    auto structure = draft;
    auto& ep = structure.episodes[0]; ep.shots[0].design.durationSeconds = 1;
    auto next = ep.shots[0]; next.id = QUuid::createUuid().toString(QUuid::WithoutBraces); next.sortOrder = 1;
    ep.shots.append(next);
    structure.soundCues[0].shotId = next.id;
    auto plan = soundMixPlan(structure, episode, "中文", scene, {});
    require(plan.value("ready").toBool() && plan.value("sources").toList().first().toMap().value("startMilliseconds").toInt() == 1000,
        "planned shot offset incorrect");
    structure.episodes[0].shots[0].design.durationSeconds = 0;
    require(!soundMixPlan(structure, episode, "中文", scene, {}).value("ready").toBool()
        && soundMixPlan(structure, episode, "中文", scene, next.id).value("ready").toBool(), "unknown duration treated as zero or prevents narrow scope");
    QString summary;
    require(editStoryStructure(&structure, "merge_shot", episode, shot, {}, &summary, &error), error);
    require(structure.soundCues[0].shotId == shot && structure.soundCues[0].positionUnresolved, "shot merge silently repositioned sound");
    structure = draft; structure.episodes[0].shots[0].design.durationSeconds = 2;
    require(editStoryStructure(&structure, "split_shot", episode, shot, "1", &summary, &error), error);
    require(structure.soundCues[0].positionUnresolved, "shot split kept uncertain position confirmed");
    structure = draft;
    auto nextEpisode = structure.episodes[0]; nextEpisode.id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    nextEpisode.scenes.clear(); nextEpisode.shots.clear(); nextEpisode.scriptBlocks.clear(); nextEpisode.scriptVersions.clear();
    structure.episodes.append(nextEpisode); structure.soundCues[0].episodeId = nextEpisode.id;
    structure.soundCues[0].sceneId.clear(); structure.soundCues[0].shotId.clear();
    require(editStoryStructure(&structure, "merge_episode", episode, {}, {}, &summary, &error), error);
    require(structure.soundCues[0].episodeId == episode && structure.soundCues[0].positionUnresolved, "episode merge reuses wrong origin");
    auto broken = draft; broken.soundCues[0].positionUnresolved = true;
    require(!soundMixPlan(broken, episode, "中文", scene, shot).value("ready").toBool(), "unresolved placement mixed");
    for (int mode = 0; mode < 4; ++mode) {
        ProjectPackageContents contents; contents.storyAndScript = mode != 1; contents.storyboard = mode != 2; contents.media = mode != 3;
        const auto package = root.filePath(QString::number(mode) + ".sfpackage"); ProjectInfo restored;
        require(ProjectPackageService::createPackage(source, package, contents, &error) && ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
        require(c.openProject(restored.path), c.errorMessage());
        if (mode == 1) {
            require(c.soundCues().isEmpty() && !QFileInfo::exists(QDir(restored.path).filePath("media/originals/sound-audio")), "excluded sound leaked");
        } else {
            auto snap = c.soundCueSnapshot(id(c.soundCues()));
            require(snap.value("candidates").toList().size() == 1, "candidate lost");
            if (mode == 2) require(snap.value("cue").toMap().value("shotId").toString().isEmpty() && snap.value("cue").toMap().value("positionUnresolved").toBool(), "excluded shot silently changed coordinates");
            if (mode == 3) require(snap.value("candidates").toList().first().toMap().value("fileMissing").toBool(), "missing media invisible");
        }
        require(c.closeProject(), c.errorMessage());
    }
    require(c.openProject(path), c.errorMessage());
    const auto asset = c.soundCueSnapshot(cue).value("candidates").toList().first().toMap().value("asset").toMap();
    const auto stored = QDir(path).filePath(asset.value("relativePath").toString());
    { QFile f(stored); require(f.open(QIODevice::ReadWrite) && f.seek(100) && f.write("x", 1) == 1, "tamper fixture"); }
    require(a.preview(cue, clip), a.message()); waitFor([&] { return !a.busy(); }); require(a.status() == "failed", "tampering not detected");
    require(c.closeProject(), c.errorMessage());
    db(database, [](auto& d) { sql(d, "UPDATE sound_cues SET data_json=json_set(data_json,'$.gain','bad')"); });
    const auto raw = bytes(database); require(!c.openProject(path) && bytes(database) == raw, "corruption accepted/modified");
    std::cout << "PASS cancellation, rollback/cleanup, copy, filtered packages, unresolved positions, SHA and corrupt records\n";
}
void migration()
{
    QTemporaryDir root; ProjectController c; DialogueAudioController a(&c);
    const auto file = root.filePath("sound.wav"); require(writeSilentWave(file), "fixture");
    require(c.setLibraryRoot(root.path()) && c.createProject("Migration", {})
        && c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "Line"}, {"language", "中文"}, {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage());
    const auto line = id(c.dialogueLines()), path = c.currentProjectPath(), database = QDir(path).filePath("project.sqlite");
    require(a.importRecording(line, QUrl::fromLocalFile(file), "Original", "Self", "unknown", {}), a.message());
    waitFor([&] { return !a.busy(); }); require(a.status() == "completed", a.message());
    require(c.closeProject(), c.errorMessage());
    db(database, [](auto& d) {
        sql(d, "DROP TABLE IF EXISTS voice_authorizations"); sql(d, "DROP TABLE sound_cues"); sql(d, "DROP TABLE IF EXISTS edit_sequence_history"); sql(d, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(d, "DROP TABLE IF EXISTS subtitle_tracks"); sql(d, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(d, "PRAGMA user_version=26");
        sql(d, "UPDATE dialogue_lines SET data_json=json_remove(data_json,'$.audioCandidates[0].positionUnresolved','$.audioCandidates[0].mediaLink')");
        sql(d, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].endFrame',0)");
    });
    const auto brokenRange = bytes(database);
    require(!c.openProject(path) && bytes(database) == brokenRange, "semantic audio corruption committed schema migration");
    db(database, [](auto& d) { sql(d, "UPDATE dialogue_lines SET data_json=json_set(data_json,'$.audioCandidates[0].endFrame',12800)"); });
    require(c.openProject(path), c.errorMessage());
    require(c.dialogueAudioSnapshot(line).value("candidates").toList().size() == 1
        && !c.dialogueAudioSnapshot(line).value("candidates").toList().first().toMap().value("positionUnresolved").toBool(), "migration lost old audio");
    require(!QDir(QDir(path).filePath("backups/migrations")).entryList({"before-schema-27-*.sqlite"}, QDir::Files).isEmpty(), "backup absent");
    require(c.closeProject(), c.errorMessage());
    db(database, [](auto& d) { sql(d, "DROP TABLE IF EXISTS edit_sequence_history"); sql(d, "DROP TABLE IF EXISTS edit_sequence_versions"); sql(d, "DROP TABLE IF EXISTS subtitle_tracks"); sql(d, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(d, "PRAGMA user_version=26"); });
    const auto conflict = bytes(database); require(!c.openProject(path) && bytes(database) == conflict, "conflict overwritten");
    db(database, [](auto& d) { sql(d, "DROP TABLE IF EXISTS voice_authorizations"); sql(d, "DROP TABLE sound_cues"); });
    const auto invalid = bytes(database); require(!c.openProject(path) && bytes(database) == invalid, "unknown v26 position field overwritten");
    std::cout << "PASS v26 real audio migration, backup, conflict and malformed-field rollback\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QCoreApplication::setOrganizationName("SceneForgeTests");
    QCoreApplication::setApplicationName("SoundCueTests");
    QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    try { candidatesAndMix(); failuresAndPackages(); migration(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
