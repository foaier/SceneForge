#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencestructure.h"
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
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location location = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(location.line()) + ": " + message).toStdString()); }
QString uuid() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QString id(const QVariantList& list, qsizetype index = 0) { return list[index].toMap().value("id").toString(); }
bool close(ProjectController& controller)
{
    controller.retrySave(); QElapsedTimer timer; timer.start();
    while (controller.saveStatus() != "saved" && controller.saveStatus() != "failed" && timer.elapsed() < 10000) {
        QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec();
    }
    require(controller.saveStatus() == "saved", controller.errorMessage());
    return controller.closeProject();
}
void db(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = uuid();
    { auto connection = QSqlDatabase::addDatabase("QSQLITE", name); connection.setDatabaseName(path);
      require(connection.open(), connection.lastError().text()); action(connection); connection.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& database, const QString& statement)
{ QSqlQuery q(database); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& database, const QString& statement)
{ QSqlQuery q(database); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path)
{ QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
EditSequenceDraft fixture(const QString& episode)
{
    // 本夹具只验证结构持久化，不把虚构资产标作可播放媒体。
    EditSequenceDraft s;
    s.sequenceId = uuid(); s.versionId = uuid(); s.revisionId = uuid(); s.episodeId = episode;
    s.name = QStringLiteral("不可泄漏的剪辑版本名"); s.language = QStringLiteral("中文");
    s.frameRate = {30000, 1001};
    SequenceVideoClip video{uuid(), uuid(), {uuid(), QString(64, 'a'), uuid(), 0}, s.frameRate, 120, 7, 37, 0};
    s.videoTracks.append({uuid(), QStringLiteral("画面"), true, {video}});
    SequenceAudioClip voice;
    voice.id = uuid(); voice.dialogueId = uuid(); voice.candidateId = uuid();
    voice.source = {uuid(), QString(64, 'b'), uuid(), 0};
    voice.sourceSampleRate = 44100; voice.sourceSampleCount = 441000;
    voice.sourceIn = 173; voice.sourceOut = 44273; voice.startSample = 1602;
    s.audioTracks.append({uuid(), QStringLiteral("对白"), false, {voice}});
    return s;
}
ProjectDraft load(const QString& path)
{
    ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
    require(repository.setLibraryRoot(QFileInfo(path).absolutePath(), &error)
        && repository.openProject(path, &info, &error) && repository.loadDraft(&draft, &error), error);
    return draft;
}
void persistence()
{
    QTemporaryDir root; ProjectRepository r; ProjectInfo info; ProjectDraft draft; QString error;
    require(r.setLibraryRoot(root.path(), &error) && r.createProject("Sequence storage", {}, "series", &info, &error)
        && r.loadDraft(&draft, &error), error);
    const auto database = QDir(info.path).filePath("project.sqlite");
    auto original = fixture(draft.episodes[0].id);
    EditSequenceDraft second;
    require(forkEditSequenceVersion(original, "English edit", &second, &error), error);
    second.language = "English"; second.audioTracks[0].clips[0].gainDb = -3;
    draft.editSequences = {original, second};
    require(r.saveDraft(draft, &error), error);
    ProjectDraft reopened;
    require(r.loadDraft(&reopened, &error) && reopened.editSequences == draft.editSequences, error);
    db(database, [&](auto& d) {
        require(scalar(d, "PRAGMA user_version") == "64", "new schema version");
        require(scalar(d, "SELECT count(*) FROM content_history WHERE scope_type='project' AND json_array_length(snapshot_json,'$.editSequences')=2").toInt() > 0,
            "missing sequence history");
    });
    const auto saved = draft.editSequences;
    auto changed = draft; auto& sequence = changed.editSequences[1];
    auto clips = sequence.audioTracks[0].clips; clips[0].startSample += 41;
    require(replaceSequenceAudioClips(&sequence, sequence.revisionId, sequence.audioTracks[0].id, clips, &error), error);
    QString historyCount;
    db(database, [&](auto& d) {
        historyCount = scalar(d, "SELECT count(*) FROM content_history");
        sql(d, "CREATE TRIGGER reject_sequences BEFORE INSERT ON edit_sequence_versions BEGIN SELECT RAISE(ABORT,'controlled failure'); END");
    });
    require(!r.saveDraft(changed, &error) && !error.isEmpty() && r.loadDraft(&reopened, &error)
        && reopened.editSequences == saved, "failed save lost previous versions");
    db(database, [&](auto& d) {
        require(scalar(d, "SELECT count(*) FROM content_history") == historyCount, "failed save changed history");
        sql(d, "DROP TRIGGER reject_sequences");
    });
    require(r.saveDraft(changed, &error), error);
    r.closeProject();
    require(r.openProject(info.path, &info, &error) && r.loadDraft(&reopened, &error)
        && reopened.editSequences == changed.editSequences && reopened.editSequences[0] == original, "reopen/version isolation");
    auto invalid = changed; invalid.editSequences[0].episodeId = uuid();
    require(!r.saveDraft(invalid, &error), "accepted missing episode");
    invalid = changed; invalid.editSequences.append(invalid.editSequences[0]);
    require(!r.saveDraft(invalid, &error), "accepted duplicate version");
    invalid = changed; invalid.editSequences[0].parentVersionId = second.versionId;
    require(!r.saveDraft(invalid, &error), "accepted cyclic version ancestry");
    invalid = changed; invalid.editSequences[1].sequenceId = uuid();
    require(!r.saveDraft(invalid, &error), "accepted parent in another sequence");
    invalid = changed; invalid.editSequences[1].revisionId = original.versionId;
    require(!r.saveDraft(invalid, &error), "accepted global identity collision");
    invalid = changed; invalid.editSequences[0].parentVersionId = changed.editSequences[1].revisionId;
    require(!r.saveDraft(invalid, &error), "accepted revision identity as parent version");
    require(r.loadDraft(&reopened, &error) && reopened.editSequences == changed.editSequences, error);
    r.closeProject();
    // 内外身份不一致、损坏 JSON 均不能在打开作品时自动重写。
    db(database, [](auto& d) { sql(d, "UPDATE edit_sequence_versions SET sequence_id='bad'"); });
    const auto corrupt = bytes(database);
    require(r.openProject(info.path, &info, &error) && !r.loadDraft(&reopened, &error)
        && reopened.editSequences == changed.editSequences && bytes(database) == corrupt, "loaded/rewrote mismatched storage keys");
    r.closeProject();
    std::cout << "PASS sequence persistence, history, independent edits, transaction rollback, missing episode and corrupt keys\n";
}
void migrations()
{
    QTemporaryDir root; ProjectRepository r; ProjectInfo info; ProjectDraft draft; QString error;
    require(r.setLibraryRoot(root.path(), &error) && r.createProject("Sequence migration", {}, "series", &info, &error), error);
    const auto database = QDir(info.path).filePath("project.sqlite"); r.closeProject();
    db(database, [](auto& d) { sql(d, "DROP TABLE IF EXISTS edit_sequence_history"); sql(d, "DROP TABLE edit_sequence_versions"); sql(d, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(d, "PRAGMA user_version=35"); });
    require(r.openProject(info.path, &info, &error) && r.loadDraft(&draft, &error) && draft.editSequences.isEmpty(), error);
    r.closeProject();
    const auto backups = QDir(QDir(info.path).filePath("backups/migrations")).entryInfoList({"before-schema-36-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "missing v35 backup");
    db(backups[0].absoluteFilePath(), [](auto& d) {
        require(scalar(d, "PRAGMA user_version") == "35" && !d.tables().contains("edit_sequence_versions")
            && d.tables().contains("subtitle_tracks"), "backup did not preserve v35");
    });
    db(database, [](auto& d) { sql(d, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(d, "PRAGMA user_version=35"); });
    auto before = bytes(database);
    require(!r.openProject(info.path, &info, &error) && bytes(database) == before, "future table conflict mutated database");
    db(database, [](auto& d) {
        sql(d, "DROP TABLE IF EXISTS edit_sequence_history"); sql(d, "DROP TABLE edit_sequence_versions");
        sql(d, "INSERT INTO subtitle_tracks SELECT 'bad',episode_id,'{}' FROM episodes LIMIT 1");
    });
    before = bytes(database);
    require(!r.openProject(info.path, &info, &error) && bytes(database) == before, "malformed prior subtitles migrated");
    db(database, [](auto& d) { sql(d, "DELETE FROM subtitle_tracks"); });
    require(r.openProject(info.path, &info, &error) && r.loadDraft(&draft, &error), error);
    std::cout << "PASS v35 migration, original backup, conflicting future table, malformed prior data and retry\n";
}
void packages()
{
    QTemporaryDir root; ProjectRepository r; ProjectInfo info; ProjectDraft draft; QString error;
    require(r.setLibraryRoot(root.path(), &error) && r.createProject("Sequence packages", {}, "series", &info, &error)
        && r.loadDraft(&draft, &error), error);
    draft.editSequences = {fixture(draft.episodes[0].id)};
    require(r.saveDraft(draft, &error), error); r.closeProject();
    for (int mode = 0; mode < 7; ++mode) {
        ProjectPackageContents contents;
        if (mode == 1) contents.storyAndScript = false;
        if (mode == 2) contents.storyboard = false;
        if (mode == 3) contents.versions = false;
        if (mode == 4) contents.media = false;
        if (mode == 5) contents.creativeBible = false;
        if (mode == 6) contents.visualReferences = false;
        const auto package = root.filePath("package-" + QString::number(mode)); ProjectInfo restored;
        require(ProjectPackageService::createPackage(info, package, contents, &error)
            && ProjectPackageService::restorePackage(package, root.path(), &restored, &error), error);
        const auto copy = load(restored.path);
        if (mode >= 1 && mode <= 3) {
            require(copy.editSequences.isEmpty(), "excluded sequence retained");
            db(QDir(restored.path).filePath("project.sqlite"), [](auto& d) {
                require(scalar(d, "SELECT count(*) FROM content_history WHERE instr(snapshot_json,'editSequences')>0") == "0",
                    "sequence leaked through history");
            });
        } else require(copy.editSequences == draft.editSequences, "included sequence changed");
    }
    require(load(info.path).editSequences == draft.editSequences, "package mutated source");
    std::cout << "PASS seven package scopes, exact included snapshots and excluded history removal\n";
}
void structureHelpers()
{
    ProjectDraft draft; const auto from = uuid(), to = uuid();
    const auto original = fixture(from); EditSequenceDraft second; QString error;
    require(forkEditSequenceVersion(original, "Second", &second, &error), error);
    draft.editSequences = {original, second};
    const auto oldShot = original.videoTracks[0].clips[0].shotId, newShot = uuid();
    const auto oldLine = original.audioTracks[0].clips[0].dialogueId;
    const auto oldCandidate = original.audioTracks[0].clips[0].candidateId;
    DialogueLineDraft line; line.id = oldLine; line.episodeId = from;
    DialogueAudioDraft audio; audio.id = oldCandidate; audio.assetId = original.audioTracks[0].clips[0].source.assetId;
    line.audioCandidates.append(audio); draft.dialogueLines.append(line);
    QHash<QString, QString> candidateIds, cueIds;
    const auto lineIds = copyEpisodeDialogueLines(&draft, from, to, {}, {}, {}, {}, {{oldShot, newShot}}, &candidateIds);
    SoundCueDraft cue; cue.id = uuid(); cue.episodeId = from;
    SoundCandidateDraft sound; sound.id = uuid(); cue.candidates.append(sound); draft.soundCues.append(cue);
    copyEpisodeSoundCues(&draft, from, to, {}, {}, &cueIds, &candidateIds);
    require(candidateIds.value(sound.id) == draft.soundCues[1].candidates[0].id
        && cueIds.value(cue.id) == draft.soundCues[1].id, "sound copy did not return actual candidate/owner IDs");
    const auto newLine = lineIds.value(oldLine), newCandidate = candidateIds.value(oldCandidate);
    require(!newLine.isEmpty() && newLine != oldLine && !newCandidate.isEmpty() && newCandidate != oldCandidate,
        "dialogue copy did not return new IDs");
    copyEpisodeEditSequences(&draft, from, to, {{oldShot, newShot}}, lineIds, cueIds, candidateIds);
    require(draft.editSequences.size() == 4 && draft.editSequences[0] == original && draft.editSequences[1] == second, "copy changed original");
    const auto& a = draft.editSequences[2]; const auto& b = draft.editSequences[3];
    require(validateEditSequence(a, &error) && validateEditSequence(b, &error), error);
    require(a.sequenceId != original.sequenceId && a.sequenceId == b.sequenceId && b.parentVersionId == a.versionId
        && a.videoTracks[0].id != original.videoTracks[0].id && a.videoTracks[0].id == b.videoTracks[0].id
        && a.audioTracks[0].clips[0].id == b.audioTracks[0].clips[0].id, "copy version identity map");
    require(a.videoTracks[0].clips[0].shotId == newShot && a.audioTracks[0].clips[0].dialogueId == newLine
        && a.audioTracks[0].clips[0].candidateId == newCandidate
        && a.audioTracks[0].clips[0].source == original.audioTracks[0].clips[0].source, "copy source map");
    const auto before = a;
    relocateEpisodeEditSequences(&draft, to, from);
    require(draft.editSequences[2].episodeId == from && draft.editSequences[2].revisionId != before.revisionId
        && draft.editSequences[2].audioTracks == before.audioTracks && draft.editSequences[2].videoTracks == before.videoTracks,
        "merge guessed timeline offset");
    std::cout << "PASS copy identity/candidate remapping, fork parent isolation and merge preserves actual ranges\n";
}
void controllerStructure()
{
    QTemporaryDir root; ProjectController c;
    require(c.setLibraryRoot(root.path()) && c.createProject("Sequence structure", {}, "series")
        && c.createScene() && c.createScene(), c.errorMessage());
    const auto episode = c.currentEpisodeId(), secondScene = id(c.scenes(), 1);
    require(c.createShot(secondScene), c.errorMessage());
    const auto shot = id(c.shots()), path = c.currentProjectPath();
    require(close(c), c.errorMessage());
    ProjectRepository r; ProjectInfo info; ProjectDraft draft; QString error;
    require(r.setLibraryRoot(root.path(), &error) && r.openProject(path, &info, &error) && r.loadDraft(&draft, &error), error);
    auto original = fixture(episode); original.videoTracks[0].clips[0].shotId = shot;
    draft.editSequences = {original}; require(r.saveDraft(draft, &error), error); r.closeProject();
    require(c.openProject(path) && c.duplicateEpisode(episode), c.errorMessage());
    const auto copy = id(c.episodes(), 1);
    require(close(c), c.errorMessage());
    draft = load(path);
    require(draft.editSequences.size() == 2 && draft.editSequences[0] == original
        && draft.editSequences[1].episodeId == copy && draft.editSequences[1].videoTracks[0].clips[0].shotId != shot,
        "controller did not duplicate sequence");
    require(c.openProject(path) && c.removeEpisode(copy) && close(c), c.errorMessage());
    require(load(path).editSequences == QList<EditSequenceDraft>{original}, "episode deletion left sequence");
    require(c.openProject(path) && c.selectEpisode(episode)
        && c.applyStoryStructure(c.storyStructureSnapshot(), "split_episode", episode, secondScene) && close(c), c.errorMessage());
    draft = load(path);
    require(draft.episodes.size() == 2 && draft.editSequences == QList<EditSequenceDraft>{original}, "split guessed sequence ownership or offset");
    const auto splitEpisode = draft.episodes[1].id;
    require(r.openProject(path, &info, &error), error);
    auto tail = fixture(splitEpisode); draft.editSequences.append(tail);
    require(r.saveDraft(draft, &error), error); r.closeProject();
    require(c.openProject(path) && c.selectEpisode(episode)
        && c.applyStoryStructure(c.storyStructureSnapshot(), "merge_episode", episode, {}) && close(c), c.errorMessage());
    draft = load(path);
    require(draft.episodes.size() == 1 && draft.editSequences.size() == 2 && draft.editSequences[0] == original
        && draft.editSequences[1].episodeId == episode && draft.editSequences[1].revisionId != tail.revisionId
        && draft.editSequences[1].audioTracks == tail.audioTracks && draft.editSequences[1].videoTracks == tail.videoTracks,
        "controller merged timelines using planned duration");
    std::cout << "PASS controller episode duplicate/remove/split/merge and reopening\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTest"); QCoreApplication::setApplicationName("EditSequenceStorageTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    try { persistence(); migrations(); packages(); structureHelpers(); controllerStructure(); return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
