#include "../src/project/sequencegroups.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencediff.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/editsequencehistory.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/sequencesubtitles.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& query) { QSqlQuery q(db); require(q.exec(query), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& query)
{ QSqlQuery q(db); require(q.exec(query) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
EditSequenceDraft read(const QVariantMap& snapshot)
{
    EditSequenceDraft sequence; QString error;
    require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot["sequence"].toMap())).toJson(), &sequence, &error), error); return sequence;
}
struct Fixture {
    QTemporaryDir root; ProjectController c; QString path, version, dbPath, sceneId;
    explicit Fixture(int subtitleSegments = 0) {
        ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(), &error) && repository.createProject("Groups", {}, "series", &info, &error)
            && repository.loadDraft(&draft, &error), error);
        SceneDraft scene; scene.id = id(); sceneId = scene.id; scene.title = "场次"; draft.episodes[0].scenes = {scene};
        EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = draft.episodes[0].id; s.name = "原版"; s.language = "中文";
        SequenceVideoClip video; video.id = id(); video.source = {id(), QString(64, 'a'), id(), 0}; video.sourceFrameCount = 250; video.sourceIn = 5; video.sourceOut = 55; video.startFrame = 25;
        s.videoTracks = {{id(), "画面", true, {video}}};
        SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 0}; audio.sourceSampleRate = 44100;
        audio.sourceSampleCount = 441000; audio.sourceIn = 123; audio.sourceOut = 44123; audio.startSample = 60017;
        s.audioTracks = {{id(), "声音", false, {audio}}};
        s.subtitleBindings = {{id(), id(), id(), sequenceTimelineDigest(s), 0, 1000, 60017}};
        if (subtitleSegments > 0) {
            SubtitleTrackDraft track; track.id = s.subtitleBindings[0].trackId; track.revisionId = s.subtitleBindings[0].trackRevisionId;
            track.episodeId = s.episodeId; track.language = s.language;
            for (int i = 0; i < subtitleSegments; ++i) {
                SubtitleSegmentDraft segment; segment.id = id(); segment.revisionId = id(); segment.dialogueId = id(); segment.candidateId = id();
                segment.text = "字幕"; segment.startMilliseconds = i; segment.endMilliseconds = i + 1; track.segments.append(segment);
            }
            s.subtitleBindings[0].sourceOutMilliseconds = subtitleSegments; draft.subtitleTracks = {track};
        }
        draft.editSequences = {s};
        // 本夹具只验证编辑及存储，不把虚构来源当作实际媒体验收。
        require(repository.saveDraft(draft, &error), error); repository.closeProject();
        path = info.path; dbPath = QDir(path).filePath("project.sqlite"); version = s.versionId;
        require(c.setLibraryRoot(root.path()) && c.openProject(path), c.errorMessage());
    }
    QVariantMap snapshot() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() { return read(snapshot()); }
    QVariantMap values() {
        const auto s = sequence(); return {{"name", "场次单元"}, {"kind", "scene"}, {"sourceId", sceneId},
            {"memberIds", QVariantList{s.videoTracks[0].clips[0].id, s.audioTracks[0].clips[0].id, s.subtitleBindings[0].id}}};
    }
};
void codecAndReuse()
{
    Fixture f; const auto original = f.sequence(); auto s = original;
    const auto ids = f.values()["memberIds"].toStringList();
    s.groups = {{id(), id(), "单元", "scene", f.sceneId, ids}};
    QString error; QByteArray encoded; require(encodeEditSequence(s, &encoded, &error), error);
    const auto json = QJsonDocument::fromJson(encoded).object();
    require(json["formatVersion"] == 6 && read({{"sequence", json.toVariantMap()}}) == s, "group codec round trip");
    require(sequenceTimelineDigest(original) == sequenceTimelineDigest(s), "organization changed subtitle time digest");
    for (const auto& item : compareSequenceContents(original, s)) require(item.toMap()["objectPath"].toString().startsWith("/groups"), "metadata-only group changed other fields");
    for (const auto field : {"id", "unitId", "name", "kind", "sourceId", "memberIds"}) {
        auto broken = json; auto list = broken["groups"].toArray(); auto group = list[0].toObject(); group.remove(field); list[0] = group; broken["groups"] = list;
        auto output = original; require(!decodeEditSequence(QJsonDocument(broken).toJson(), &output, &error) && output == original, "missing group field accepted or output replaced");
    }
    for (const auto member : {id(), s.videoTracks[0].id, s.groups[0].id}) {
        auto broken = s; broken.groups[0].memberIds = {member}; require(!validateEditSequence(broken, &error), "unknown/track/group member accepted");
    }
    auto broken = s; broken.groups[0].memberIds.append(ids[0]); require(!validateEditSequence(broken, &error), "duplicate member accepted");
    broken = s; broken.groups[0].id = s.videoTracks[0].id; require(!validateEditSequence(broken, &error), "colliding group accepted");
    QStringList notices; EditSequenceDraft reused;
    require(reuseSequenceGroup(s, s.groups[0].id, s, 100, &reused, &notices, &error), error);
    require(reused.videoTracks.size() == 2 && reused.audioTracks.size() == 2 && reused.groups.size() == 2 && reused.subtitleBindings.size() == 2, "reused content missing");
    const auto& video = reused.videoTracks[1].clips[0]; const auto& audio = reused.audioTracks[1].clips[0];
    require(video.startFrame == 100 && video.sourceIn == 5 && video.sourceOut == 55 && video.source == s.videoTracks[0].clips[0].source, "video source or placement changed");
    require(audio.startSample == 204017 && audio.sourceIn == 123 && audio.sourceOut == 44123 && audio.sourceSampleRate == 44100
        && reused.subtitleBindings[1].startSample == audio.startSample, "audio/subtitle relative timing lost");
    require(reused.groups[1].unitId == s.groups[0].unitId && reused.groups[1].id != s.groups[0].id
        && reused.videoTracks[0] == s.videoTracks[0] && reused.audioTracks[0] == s.audioTracks[0], "reuse overwrote old content");
    auto sentinel = original;
    require(!reuseSequenceGroup(s, s.groups[0].id, s, 86400LL * 25 - 1, &sentinel, &notices, &error) && sentinel == original, "overlong reuse changed target");
    auto target = original; target.videoTracks.clear(); target.audioTracks.clear(); target.subtitleBindings.clear(); target.frameRate = {30000, 1001};
    require(reuseSequenceGroup(s, s.groups[0].id, target, 300, &reused, &notices, &error), error);
    require(reused.videoTracks[0].clips[0].startFrame == 300 && reused.videoTracks[0].clips[0].sourceRate == s.frameRate
        && reused.audioTracks[0].clips[0].startSample == 492449 && reused.subtitleBindings[0].startSample == 492449, "mixed rate placement not at exact source coordinates");
    std::cout << "PASS strict group codec, metadata-only digest, independent copies, exact native trim, frame/sample offsets and refusal rollback\n";
}
void editsStorageAndHistory()
{
    Fixture f; const auto before = f.sequence(); const auto stale = f.snapshot();
    require(!f.c.saveEditSequenceGroup(f.snapshot(), {}, f.values(), false) && f.sequence() == before, "unconfirmed group saved");
    require(f.c.saveEditSequenceGroup(f.snapshot(), {}, f.values(), true), f.c.errorMessage());
    const auto group = f.sequence().groups[0];
    require(!f.c.saveEditSequenceGroup(stale, {}, f.values(), true), "stale group saved");
    const auto copied = f.c.copyEditSequence(f.snapshot(), "独立版本"); require(!copied.isEmpty(), f.c.errorMessage());
    const auto copy = f.c.editSequenceSnapshot(copied)["sequence"];
    const auto report = f.c.editSequenceGroups(f.snapshot());
    require(report["groups"].toList()[0].toMap()["uses"].toList().size() == 2, "linked version scope missing");
    require(f.c.previewReuseEditSequenceGroup(f.snapshot(), copied, group.id, "150")["ready"].toBool(), "reuse preview failed");
    require(!f.c.applyReuseEditSequenceGroup(f.snapshot(), copied, group.id, "150", false), "unconfirmed reuse saved");
    const auto history = f.c.editSequenceHistory(f.snapshot()); const auto state = f.sequence();
    for (const auto table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER group_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'controlled failure'); END").arg(table)); });
        require(!f.c.applyReuseEditSequenceGroup(f.snapshot(), copied, group.id, "150", true) && f.sequence() == state
            && f.c.editSequenceHistory(f.snapshot()) == history, "failed reuse modified content/history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER group_failure"); });
    }
    require(f.c.applyReuseEditSequenceGroup(f.snapshot(), copied, group.id, "150", true), f.c.errorMessage());
    require(f.sequence().groups.size() == 2 && f.c.editSequenceSnapshot(copied)["sequence"] == copy, "copy modified source version");
    require(f.c.undoEditSequence(f.snapshot()) && sameSequenceContent(f.sequence(), state) && f.c.redoEditSequence(f.snapshot()), "reuse undo/redo failed");
    require(f.c.removeEditSequenceClip(f.snapshot(), state.videoTracks[0].clips[0].id, true), f.c.errorMessage());
    require(f.sequence().groups[0].memberIds.size() == 2 && f.c.undoEditSequence(f.snapshot()) && f.sequence().groups[0].memberIds.size() == 3, "member removal cleanup/undo failed");
    require(f.c.removeEditSequenceSubtitleBinding(f.snapshot(), state.subtitleBindings[0].id, true), f.c.errorMessage());
    require(f.sequence().groups[0].memberIds.size() == 2 && f.c.undoEditSequence(f.snapshot()), "subtitle cleanup failed");
    require(f.c.removeEditSequenceTrack(f.snapshot(), state.audioTracks[0].id, true), f.c.errorMessage());
    require(f.sequence().groups[0].memberIds.size() == 2 && f.c.undoEditSequence(f.snapshot()), "track cleanup failed");
    const auto saved = f.sequence();
    require(f.c.closeProject() && f.c.openProject(f.path) && f.sequence() == saved, "reopening changed group");
    require(f.c.duplicateEpisode(saved.episodeId), f.c.errorMessage());
    QElapsedTimer saveTimer; saveTimer.start();
    while (f.c.saveStatus() != "saved" && f.c.saveStatus() != "failed" && saveTimer.elapsed() < 10000) {
        QCoreApplication::processEvents(); QThread::msleep(2);
    }
    require(f.c.saveStatus() == "saved", f.c.errorMessage());
    const auto duplicate = read(f.c.editSequenceSnapshot(f.c.editSequences()[0].toMap()["versionId"].toString()));
    require(duplicate.groups[0].unitId != group.unitId && duplicate.groups[0].sourceId != f.sceneId
        && duplicate.groups[0].memberIds[0] != group.memberIds[0], "episode copy reused identities");
    require(f.c.selectEpisode(saved.episodeId), f.c.errorMessage());
    ProjectInfo info; ProjectDraft draft; QString error;
    require(f.c.captureEditSequence(f.snapshot(), &info, &draft, &error), error);
    require(f.c.closeProject(), f.c.errorMessage());
    const auto packagePath = f.root.filePath("groups.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, packagePath, ProjectPackageContents{}, &error)
        && ProjectPackageService::restorePackage(packagePath, f.root.path(), &restored, &error)
        && f.c.openProject(restored.path) && f.c.selectEpisode(saved.episodeId) && f.sequence() == saved, error + f.c.errorMessage());
    std::cout << "PASS scope report, confirmation/stale guards, failure rollback, independent reuse, undo/redo, deletion cleanup, episode copy/reopen/package\n";
}
void subtitleOnlyReuse()
{
    Fixture f; auto s = f.sequence();
    s.groups = {{id(), id(), "字幕单元", "overlay", {}, {s.subtitleBindings[0].id}}};
    ProjectDraft draft;
    SubtitleTrackDraft track; track.id = s.subtitleBindings[0].trackId; track.revisionId = s.subtitleBindings[0].trackRevisionId;
    track.episodeId = s.episodeId; track.language = s.language;
    SubtitleSegmentDraft segment; segment.id = id(); segment.revisionId = id(); segment.text = "需要复核新位置";
    segment.startMilliseconds = 0; segment.endMilliseconds = 1000; track.segments = {segment}; draft.subtitleTracks = {track};
    require(sequenceSubtitleSelection(draft, s, 0, 500000)["staleBindings"] == 0, "original subtitle mapping not confirmed");
    EditSequenceDraft reused; QStringList notices; QString error;
    require(reuseSequenceGroup(s, s.groups[0].id, s, 100, &reused, &notices, &error), error);
    const auto selection = sequenceSubtitleSelection(draft, reused, 0, 500000);
    require(sequenceTimelineDigest(reused) == sequenceTimelineDigest(s) && selection["staleBindings"] == 1
        && selection["segments"].toList().size() == 1, "subtitle-only copy silently confirmed new mapping or invalidated original");
    const auto copied = reused.subtitleBindings[1];
    require(setSequenceSubtitleBinding(draft, &reused, copied.id, copied.trackId, copied.sourceInMilliseconds,
        copied.sourceOutMilliseconds, copied.startSample, &error), error);
    require(sequenceSubtitleSelection(draft, reused, 0, 500000)["staleBindings"] == 0
        && sequenceSubtitleSelection(draft, reused, 0, 500000)["segments"].toList().size() == 2, "explicit copied mapping confirmation failed");
    std::cout << "PASS subtitle-only reuse preserves original confirmation and requires confirmation of the copied placement\n";
}
void subtitleWorkloadLimit()
{
    for (const auto segmentCount : {5000, 5001}) {
        Fixture f(segmentCount);
        auto values = f.values(); values["memberIds"] = QStringList{f.sequence().subtitleBindings[0].id};
        require(f.c.saveEditSequenceGroup(f.snapshot(), {}, values, true), f.c.errorMessage());
        const auto saved = f.sequence(); const auto history = f.c.editSequenceHistory(f.snapshot());
        const auto preview = f.c.previewReuseEditSequenceGroup(f.snapshot(), f.version, saved.groups[0].id, "150");
        const auto applied = f.c.applyReuseEditSequenceGroup(f.snapshot(), f.version, saved.groups[0].id, "150", true);
        if (segmentCount == 5000) require(preview["ready"].toBool() && applied && f.sequence().subtitleBindings.size() == 2,
            "exactly 10000 subtitle segments were refused");
        else require(!preview["ready"].toBool() && preview["error"].toString().contains("10000") && !applied
            && f.sequence() == saved && f.c.editSequenceHistory(f.snapshot()) == history, "reuse exceeded subtitle limit or altered rejected state");
    }
    std::cout << "PASS subtitle reuse accepts exact workload limit and refuses overflow without changing content/history\n";
}
void migration()
{
    Fixture f; require(f.c.closeProject(), f.c.errorMessage()); QString content, history;
    database(f.dbPath, [&](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=41"); content = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); });
    require(f.c.openProject(f.path) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote old bytes"); });
    const auto backups = QDir(QDir(f.path).filePath("backups/migrations")).entryInfoList({"before-schema-42-*.sqlite"}, QDir::Files);
    require(backups.size() == 1, "group migration backup absent");
    database(backups[0].absoluteFilePath(), [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "41"
        && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content, "backup changed source"); });
    require(f.c.openProject(f.path) && f.c.saveEditSequenceGroup(f.snapshot(), {}, f.values(), true) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=41"); }); auto original = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == original, "future group accepted in legacy DB");
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=42"); });
    require(f.c.openProject(f.path) && f.c.undoEditSequence(f.snapshot()) && f.c.closeProject(), f.c.errorMessage());
    database(f.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=41"); }); original = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == original, "future group in history accepted");
    std::cout << "PASS v41 backup, unchanged historical JSON and future group refusal in current/history\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir config;
    QCoreApplication::setOrganizationName("SceneForgeGroupTests"); QCoreApplication::setApplicationName("Groups");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, config.path());
    try { codecAndReuse(); editsStorageAndHistory(); subtitleOnlyReuse(); subtitleWorkloadLimit(); migration(); }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
    return 0;
}
