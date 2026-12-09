#include "../src/project/sequencesubtitles.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencestructure.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QElapsedTimer>
#include <QThread>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <iostream>
#include <functional>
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
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QByteArray bytes(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
SubtitleTrackDraft track(const QString& episode)
{
    SubtitleTrackDraft result; result.id = id(); result.revisionId = id(); result.episodeId = episode; result.language = "中文";
    for (int i = 0; i < 2; ++i) {
        SubtitleSegmentDraft segment; segment.id = id(); segment.revisionId = id(); segment.dialogueId = id(); segment.candidateId = id();
        segment.text = i == 0 ? "<第一句>" : "第二句"; segment.startMilliseconds = i * 500; segment.endMilliseconds = (i + 1) * 500;
        result.segments.append(segment);
    }
    return result;
}
void mapping()
{
    ProjectDraft draft; EpisodeDraft episode; episode.id = id(); draft.episodes.append(episode);
    draft.subtitleTracks = {track(episode.id)};
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = episode.id;
    s.name = "Subtitle cut"; s.language = "中文"; s.frameRate = {30000, 1001}; QString error;
    require(setSequenceSubtitleBinding(draft, &s, {}, draft.subtitleTracks[0].id, 100, 900, 48001, &error), error);
    const auto saved = s; auto selection = sequenceSubtitleSelection(draft, s, 0, 100000);
    auto cues = selection["segments"].toList();
    require(cues.size() == 2 && cues[0].toMap()["firstSample"] == 48001 && cues[0].toMap()["endSample"] == 67201
        && cues[1].toMap()["firstSample"] == 67201 && cues[1].toMap()["endSample"] == 86401 && selection["clippedSegments"] == 2, "exact mapping or source clipping");
    const qint64 boundary = 67201LL * 10000000 / 48000;
    require(activeSequenceSubtitles(selection, boundary - 1).first().toMap()["text"] == "<第一句>"
        && activeSequenceSubtitles(selection, boundary).first().toMap()["text"] == "第二句", "half-open device boundary");
    require(activeSequenceSubtitles(selection, 86401LL * 10000000 / 48000).isEmpty(), "subtitle survived endpoint");
    require(!cues[0].toMap()["audioIncluded"].toBool() && !cues[0].toMap()["pictureOverlap"].toBool()
        && !selection["issues"].toList().isEmpty(), "missing media guessed as present");
    s.name = "Rename"; s.revisionId = id();
    require(sequenceSubtitleSelection(draft, s, 0, 100000)["staleBindings"] == 0, "rename invalidated unchanged timing");
    s.width = 1280; s.height = 720;
    require(sequenceSubtitleSelection(draft, s, 0, 100000)["staleBindings"] == 1
        && sequenceSubtitleSelection(draft, s, 0, 100000)["segments"].toList().empty(), "changed timeline displayed old mapping");
    s = saved; draft.subtitleTracks[0].revisionId = id();
    require(sequenceSubtitleSelection(draft, s, 0, 100000)["staleBindings"] == 1, "changed subtitle revision accepted");
    require(setSequenceSubtitleBinding(draft, &s, s.subtitleBindings[0].id, draft.subtitleTracks[0].id, 100, 900, 48001, &error), error);
    require(sequenceSubtitleSelection(draft, s, 0, 100000)["staleBindings"] == 0, "explicit rebind failed");
    draft.subtitleTracks[0].language = "English"; const auto before = s;
    require(!setSequenceSubtitleBinding(draft, &s, {}, draft.subtitleTracks[0].id, 0, 1000, 0, &error) && s == before, "cross-language binding changed sequence");
    draft.subtitleTracks[0].language = "中文"; draft.subtitleTracks[0].positionUnresolved = true;
    require(!setSequenceSubtitleBinding(draft, &s, {}, draft.subtitleTracks[0].id, 0, 1000, 0, &error), "unknown origin guessed");
    draft.subtitleTracks[0].positionUnresolved = false;
    for (const auto& values : QList<QList<qint64>>{{-1, 100, 0}, {100, 100, 0}, {0, 1001, 0}, {0, 1000, -1}})
        require(!setSequenceSubtitleBinding(draft, &s, {}, draft.subtitleTracks[0].id, values[0], values[1], values[2], &error) && s == before, "invalid range changed sequence");
    QByteArray encoded; EditSequenceDraft decoded;
    require(encodeEditSequence(s, &encoded, &error) && decodeEditSequence(encoded, &decoded, &error) && decoded == s, "binding roundtrip");
    auto malformed = QJsonDocument::fromJson(encoded).object(); auto links = malformed["subtitleBindings"].toArray();
    auto link = links[0].toObject(); link["trackRevisionId"] = "bad"; links[0] = link; malformed["subtitleBindings"] = links;
    require(!decodeEditSequence(QJsonDocument(malformed).toJson(), &decoded, &error) && decoded == s, "invalid binding silently repaired");
}
void storage()
{
    QTemporaryDir root; ProjectRepository r; ProjectInfo info; ProjectDraft draft; QString error;
    require(r.setLibraryRoot(root.path(), &error) && r.createProject("字幕关联", {}, "series", &info, &error) && r.loadDraft(&draft, &error), error);
    draft.subtitleTracks = {track(draft.episodes[0].id)}; require(r.saveDraft(draft, &error), error); r.closeProject();
    ProjectController c; require(c.setLibraryRoot(root.path()) && c.openProject(info.path), c.errorMessage());
    const auto version = c.createEditSequence(c.editSequenceSnapshot(), "字幕剪辑", "中文", 25, 1, 1920, 1080);
    require(!version.isEmpty(), c.errorMessage()); const auto trackId = c.subtitleTracks()[0].toMap()["id"].toString();
    auto baseline = c.editSequenceSnapshot(version);
    require(c.bindEditSequenceSubtitles(baseline, {}, trackId, 0, 1000, 48001), c.errorMessage());
    require(!c.bindEditSequenceSubtitles(baseline, {}, trackId, 0, 1000, 0), "stale edit accepted");
    const auto saved = c.editSequenceSnapshot(version); const auto binding = saved["sequence"].toMap()["subtitleBindings"].toList()[0].toMap()["id"].toString();
    const auto dbPath = QDir(info.path).filePath("project.sqlite");
    database(dbPath, [](auto& db) { sql(db, "CREATE TRIGGER reject_binding BEFORE INSERT ON edit_sequence_versions BEGIN SELECT RAISE(ABORT,'controlled failure'); END"); });
    require(!c.bindEditSequenceSubtitles(saved, binding, trackId, 50, 1000, 0) && c.editSequenceSnapshot(version) == saved, "save failure changed binding");
    database(dbPath, [](auto& db) { sql(db, "DROP TRIGGER reject_binding"); });
    const auto copy = c.copyEditSequence(saved, "字幕副本"); require(!copy.isEmpty(), c.errorMessage());
    require(c.removeEditSequenceSubtitleBinding(c.editSequenceSnapshot(copy), binding, true), c.errorMessage());
    const auto formalSubtitles = c.subtitleTracks();
    const auto differences = c.compareEditSequenceVersion(c.editSequenceSnapshot(version), copy)["changes"].toList();
    bool mappedDifference = false;
    for (const auto& difference : differences) if (difference.toMap()["field"].toString().contains(QStringLiteral("字幕映射"))) mappedDifference = true;
    require(mappedDifference, "version comparison missed subtitle mapping deletion");
    require(c.undoEditSequence(c.editSequenceSnapshot(copy))
        && c.editSequenceSnapshot(copy)["sequence"].toMap()["subtitleBindings"].toList().size() == 1, "subtitle mapping undo failed");
    require(c.redoEditSequence(c.editSequenceSnapshot(copy))
        && c.editSequenceSnapshot(copy)["sequence"].toMap()["subtitleBindings"].toList().isEmpty()
        && c.subtitleTracks() == formalSubtitles, "mapping redo modified subtitle text/source");
    require(c.editSequenceSnapshot(version)["sequence"].toMap()["subtitleBindings"].toList().size() == 1 && c.subtitleTracks().size() == 1, "removal changed original or subtitle track");
    require(c.closeProject() && c.openProject(info.path), c.errorMessage());
    require(c.editSequenceSnapshot(version)["sequence"].toMap() == saved["sequence"].toMap(), "reopen lost mapping");
    require(c.duplicateEpisode(c.currentEpisodeId()), c.errorMessage());
    const auto copiedSequence = c.editSequences()[0].toMap();
    const auto copiedBindings = copiedSequence["subtitleBindings"].toList();
    require(copiedBindings.size() == 1 && copiedBindings[0].toMap()["trackId"] != trackId, "episode copy did not remap subtitle track");
    require(c.editSequenceSubtitleInfo(c.editSequenceSnapshot(copiedSequence["versionId"].toString()))["selection"].toMap()["staleBindings"] == 1, "copied sources silently confirmed");
    c.retrySave(); QElapsedTimer wait; wait.start();
    while (c.saveStatus() != "saved" && wait.elapsed() < 5000) { QCoreApplication::processEvents(); QThread::msleep(2); }
    require(c.saveStatus() == "saved" && c.closeProject(), c.errorMessage());
}
void mediaComparison()
{
    ProjectDraft draft; EpisodeDraft episode; episode.id = id(); draft.episodes = {episode}; draft.subtitleTracks = {track(episode.id)};
    auto& subtitle = draft.subtitleTracks[0]; subtitle.segments.removeLast(); subtitle.segments[0].endMilliseconds = 1000;
    MediaAssetDraft asset; asset.id = id(); asset.sha256 = QString(64, 'a'); draft.mediaAssets = {asset};
    DialogueLineDraft line; line.id = subtitle.segments[0].dialogueId; line.episodeId = episode.id; line.language = "中文"; line.text = "对白";
    DialogueAudioDraft candidate; candidate.id = subtitle.segments[0].candidateId; candidate.assetId = asset.id;
    candidate.firstFrame = 0; candidate.endFrame = 48000; candidate.format.sampleRate = 48000; candidate.status = "accepted";
    line.audioCandidates = {candidate}; draft.dialogueLines = {line};
    EditSequenceDraft sequence; sequence.sequenceId=id(); sequence.versionId=id(); sequence.revisionId=id(); sequence.episodeId=episode.id;
    sequence.name="媒体范围"; sequence.language="中文"; sequence.frameRate={25,1};
    SequenceAudioClip audio; audio.id=id(); audio.dialogueId=line.id; audio.candidateId=candidate.id;
    audio.source={asset.id,asset.sha256,id(),0}; audio.sourceSampleCount=48000; audio.sourceOut=48000;
    auto duplicate=audio; duplicate.id=id(); duplicate.startSample=48000;
    sequence.audioTracks={{id(),"对白",false,{audio,duplicate}}};
    SequenceVideoClip video; video.id=id(); video.source={id(),QString(64,'b'),id(),0}; video.sourceRate={25,1};
    video.sourceFrameCount=25; video.sourceOut=10;
    auto later=video; later.id=id(); later.sourceIn=15; later.sourceOut=25; later.startFrame=15;
    sequence.videoTracks={{id(),"有间隙的画面",true,{video,later}}};
    QString error;
    const auto inspect=[&] {
        require(setSequenceSubtitleBinding(draft,&sequence,sequence.subtitleBindings.empty()?QString{}:sequence.subtitleBindings[0].id,
            subtitle.id,0,1000,0,&error),error);
        return sequenceSubtitleSelection(draft,sequence,0,96000);
    };
    auto selection=inspect(); auto cue=selection["segments"].toList()[0].toMap();
    require(cue["audioIncluded"].toBool() && cue["audioOverlap"].toBool() && cue["audioTimingMatches"].toBool(),"matching audio not recognized");
    require(cue["pictureOverlap"].toBool() && !cue["pictureCovered"].toBool() && selection["missingDialogueSubtitles"]==1,
        "picture gap or repeated uncaptioned dialogue not reported");
    require(!cue["audioSourceDiffers"].toBool(), "matching source trim flagged");
    sequence.audioTracks[0].clips[0].sourceSampleCount=96000;
    sequence.audioTracks[0].clips[0].sourceIn=4800; sequence.audioTracks[0].clips[0].sourceOut=52800;
    selection=inspect(); cue=selection["segments"].toList()[0].toMap();
    require(cue["audioTimingMatches"].toBool() && cue["audioSourceDiffers"].toBool()
        && cue["warning"].toString().contains(QStringLiteral("录音源片段")), "equal duration concealed different source trim");
    sequence.audioTracks[0].clips[0].sourceIn=0; sequence.audioTracks[0].clips[0].sourceOut=48000;
    sequence.audioTracks[0].clips[0].startSample=2400;
    selection=inspect(); cue=selection["segments"].toList()[0].toMap();
    require(cue["audioOverlap"].toBool() && !cue["audioTimingMatches"].toBool(),"partial timing mismatch hidden");
    sequence.audioTracks[0].muted=true; sequence.videoTracks[0].visible=false;
    selection=inspect(); cue=selection["segments"].toList()[0].toMap();
    require(!cue["audioIncluded"].toBool() && !cue["pictureOverlap"].toBool(),"muted audio/hidden video treated as audible/visible");
    sequence.audioTracks[0].muted=false; sequence.videoTracks[0].visible=true;
    sequence.videoTracks[0].clips[0].sourceOut=15;
    selection=inspect(); cue=selection["segments"].toList()[0].toMap();
    require(cue["pictureCovered"].toBool(),"adjacent actual video intervals not joined");
}
void migration()
{
    QTemporaryDir root; ProjectRepository r; ProjectInfo info; ProjectDraft draft; QString error;
    require(r.setLibraryRoot(root.path(), &error) && r.createProject("迁移字幕", {}, "series", &info, &error) && r.loadDraft(&draft, &error), error);
    EditSequenceDraft sequence; sequence.sequenceId=id(); sequence.versionId=id(); sequence.revisionId=id(); sequence.episodeId=draft.episodes[0].id;
    sequence.name="旧剪辑"; sequence.language="中文"; sequence.frameRate={25,1}; draft.editSequences={sequence};
    require(r.saveDraft(draft, &error), error); r.closeProject(); const auto path = QDir(info.path).filePath("project.sqlite");
    const auto downgrade = [&](bool malformed) { database(path, [&](auto& db) {
        sql(db,"UPDATE edit_sequence_versions SET data_json=json_remove(json_set(data_json,'$.formatVersion',1),'$.subtitleBindings')");
        if (malformed) sql(db,"UPDATE edit_sequence_versions SET data_json=json_set(data_json,'$.subtitleBindings',json('[]'))");
        sql(db,"DROP TABLE IF EXISTS edit_sequence_history");
        sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=36");
    }); };
    downgrade(false);
    require(r.openProject(info.path, &info, &error) && r.loadDraft(&draft, &error) && draft.editSequences == QList<EditSequenceDraft>{sequence}, error);
    r.closeProject(); require(!QDir(QDir(info.path).filePath("backups/migrations")).entryList({"before-schema-37-*.sqlite"}).isEmpty(), "no v36 backup");
    downgrade(true); auto original = bytes(path);
    require(!r.openProject(info.path, &info, &error) && bytes(path) == original, "future-field migration modified database");
    downgrade(false); database(path, [](auto& db) { sql(db,"CREATE TRIGGER migration_failure BEFORE INSERT ON edit_sequence_versions BEGIN SELECT RAISE(ABORT,'migration failure'); END"); });
    original = bytes(path); require(!r.openProject(info.path, &info, &error) && bytes(path) == original, "failed migration changed database");
    database(path, [](auto& db) { sql(db,"DROP TRIGGER migration_failure"); });
    require(r.openProject(info.path, &info, &error) && r.loadDraft(&draft, &error) && draft.editSequences == QList<EditSequenceDraft>{sequence}, error);
}
void packagesAndStructure()
{
    QTemporaryDir root; ProjectRepository r; ProjectInfo info; ProjectDraft draft; QString error;
    require(r.setLibraryRoot(root.path(), &error) && r.createProject("字幕资料包", {}, "series", &info, &error) && r.loadDraft(&draft, &error), error);
    const auto episode=draft.episodes[0].id; draft.subtitleTracks={track(episode)};
    EditSequenceDraft sequence; sequence.sequenceId=id(); sequence.versionId=id(); sequence.revisionId=id(); sequence.episodeId=episode;
    sequence.name="带字幕的版本"; sequence.language="中文"; sequence.frameRate={25,1};
    require(setSequenceSubtitleBinding(draft,&sequence,{},draft.subtitleTracks[0].id,0,1000,17,&error),error);
    draft.editSequences={sequence}; require(r.saveDraft(draft,&error),error); r.closeProject();
    for(int mode=0;mode<6;++mode) {
        ProjectPackageContents contents;
        if(mode==1)contents.storyAndScript=false;
        if(mode==2)contents.storyboard=false;
        if(mode==3)contents.versions=false;
        if(mode==4)contents.creativeBible=false;
        if(mode==5)contents.media=false;
        ProjectInfo restored; const auto package=root.filePath("package-"+QString::number(mode));
        require(ProjectPackageService::createPackage(info,package,contents,&error)
            && ProjectPackageService::restorePackage(package,root.path(),&restored,&error),error);
        ProjectDraft copy; require(r.openProject(restored.path,&restored,&error)&&r.loadDraft(&copy,&error),error); r.closeProject();
        if(mode>=1&&mode<=3)require(copy.editSequences.empty(),"excluded bindings leaked through sequence");
        else {
            require(copy.editSequences==draft.editSequences,"included binding changed");
            const auto selection=sequenceSubtitleSelection(copy,copy.editSequences[0],0,96000);
            require(selection["staleBindings"]==(mode==4?1:0),"package filtering silently refreshed subtitle revision");
        }
    }
    const auto target=id(); EpisodeDraft second; second.id=target; draft.episodes.append(second);
    relocateSubtitleTracks(&draft,episode,target,true); relocateEpisodeEditSequences(&draft,episode,target);
    require(draft.subtitleTracks[0].positionUnresolved && sequenceSubtitleSelection(draft,draft.editSequences[0],0,96000)["staleBindings"]==1,
        "merge guessed subtitle time origin");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SequenceSubtitleTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.path());
    try { mapping(); mediaComparison(); storage(); migration(); packagesAndStructure(); std::cout << "Subtitle mapping, media comparison, invalidation, persistence, copy, migration and package scopes passed.\n"; return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
