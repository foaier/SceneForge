#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideoeffectcodec.h"
#include "../src/project/sequencemotionbinding.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line())+": "+text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE",name); db.setDatabaseName(path); require(db.open(),db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement),q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement) && q.next(),q.lastError().text()); return q.value(0).toString(); }
void write(QSqlDatabase& db, const QString& statement, const QString& value)
{ QSqlQuery q(db); q.prepare(statement); q.addBindValue(value); require(q.exec(),q.lastError().text()); }
struct Fixture {
    QTemporaryDir root; ProjectController projects; QString version, path, dbPath, clipId;
    Fixture() {
        const bool created = projects.setLibraryRoot(root.path()) && projects.createProject("运动存储",{},"series"); require(created,projects.errorMessage());
        version = projects.createEditSequence(projects.editSequenceSnapshot(),"剪辑","中文",25,1,320,180);
        require(!version.isEmpty(),projects.errorMessage()); auto candidate = sequence();
        SequenceVideoClip clip; clipId = clip.id = id(); clip.source = {id(),QString(64,'a'),id(),0};
        clip.sourceFrameCount = 100; clip.sourceIn = 10; clip.sourceOut = 21; candidate.videoTracks[0].clips = {clip}; candidate.revisionId = id();
        path = projects.currentProjectPath(); dbPath = path+"/project.sqlite"; require(projects.closeProject(),projects.errorMessage());
        ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
        require(repository.setLibraryRoot(root.path(),&error) && repository.openProject(path,&info,&error) && repository.loadDraft(&draft,&error),error);
        // 此夹具只验证保存与迁移；虚构来源不作为实际视频或跟踪质量证据。
        draft.editSequences = {candidate}; require(repository.saveDraft(draft,&error),error); repository.closeProject();
        const bool opened = projects.openProject(path); require(opened,projects.errorMessage());
    }
    QVariantMap baseline() const { return projects.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const {
        EditSequenceDraft value; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline()["sequence"].toMap())).toJson(),&value,&error),error); return value;
    }
    QVariantMap request(const QString& kind = "stabilize") const {
        auto effect = defaultSequenceVideoEffect(kind,100,id()); effect.firstFrame = 10; effect.endFrame = 21;
        if (kind != "blur") {
            SequenceMotionTrack track; track.firstFrame = 10; track.endFrame = 21; track.analysisSize = {320,180};
            const bool camera = kind == "stabilize";
            track.settings = camera ? FrameMotionSettings{FrameMotionKind::camera,{}} : FrameMotionSettings{FrameMotionKind::region,{.1,.2,.2,.3}};
            track.result.complete = true; track.result.algorithm = sequenceMotionAlgorithm(track.settings.kind);
            for (int i = 0; i < 11; ++i) {
                FrameMotionObservation sample; sample.sourceFrame = 10+i; sample.located = true; sample.transform[2] = i*.01;
                if (camera) { sample.evidencePoints = 100; sample.confidence = 1; }
                else sample.region = track.settings.region.translated(i*.01,0);
                track.result.observations.append(sample);
            }
            auto input = sequence(); input.videoTracks[0].clips[0].effects = {effect};
            track.inputDigest = sequenceMotionInputDigest(input,clipId,effect.id,{effect}); effect.motion = track; effect.enabled = true;
            effect.parameters["offsetX"].keys = {{10,0,"linear"},{15,.1,"linear"},{20,0,"hold"}};
        }
        return {{"clipId",clipId},{"effects",sequenceVideoEffectsJson({effect}).toVariantList()}};
    }
    void apply(const QVariantMap& values) {
        const auto before = baseline(), review = projects.previewEditSequenceVideoEffects(before,values);
        require(review["ready"].toBool(),review["error"].toString());
        const bool saved = projects.applyEditSequenceVideoEffects(before,values,review["confirmation"].toString()); require(saved,projects.errorMessage());
    }
};
void transactions()
{
    Fixture f; const auto baseline = f.baseline(), history = f.projects.editSequenceHistory(baseline), values = f.request();
    const auto original = f.sequence(); const auto review = f.projects.previewEditSequenceVideoEffects(baseline,values);
    require(review["ready"].toBool() && f.sequence() == original,"preview changed saved sequence");
    for (const auto* table : {"edit_sequence_versions","edit_sequence_history"}) {
        database(f.dbPath,[&](auto& db) { sql(db,QString("CREATE TRIGGER motion_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!f.projects.applyEditSequenceVideoEffects(baseline,values,review["confirmation"].toString())
            && f.sequence() == original && f.projects.editSequenceHistory(baseline) == history,"failed motion save consumed content/history");
        database(f.dbPath,[](auto& db) { sql(db,"DROP TRIGGER motion_failure"); });
    }
    auto altered = values; auto effects = altered["effects"].toList(); auto effect = effects[0].toMap();
    auto motion = effect["motion"].toMap(); motion["inputDigest"] = QString(64,'b'); effect["motion"] = motion; effects[0] = effect; altered["effects"] = effects;
    require(!f.projects.applyEditSequenceVideoEffects(baseline,altered,review["confirmation"].toString()) && f.sequence() == original,"changed evidence reused confirmation");
    f.apply(values); const auto saved = f.sequence(); const auto evidence = saved.videoTracks[0].clips[0].effects[0].motion;
    require(f.baseline()["sequence"].toMap()["formatVersion"] == 24 && evidence && evidence->result.observations.size() == 11,"motion evidence not persisted");
    require(f.projects.undoEditSequence(f.baseline()) && f.sequence().videoTracks[0].clips[0].effects.isEmpty() && f.projects.redoEditSequence(f.baseline()),"motion undo/redo");
    ProjectInfo info; ProjectDraft draft; QString error; const auto old = f.baseline();
    require(f.projects.captureEditSequence(old,&info,&draft,&error) && f.projects.closeProject() && f.projects.openProject(f.path),error);
    require(f.sequence().videoTracks == saved.videoTracks && !f.projects.applyEditSequenceVideoEffects(old,values,review["confirmation"].toString()),"reopen or stale edit failed");
    const auto copy = f.projects.copyEditSequence(f.baseline(),"独立副本"); require(!copy.isEmpty(),f.projects.errorMessage());
    const auto copyBase = f.projects.editSequenceSnapshot(copy); auto copyEffects = values["effects"].toList(); auto disabled = copyEffects[0].toMap(); disabled["enabled"] = false; copyEffects[0] = disabled;
    const QVariantMap copyValues{{"clipId",f.clipId},{"effects",copyEffects}}; const auto copyReview = f.projects.previewEditSequenceVideoEffects(copyBase,copyValues);
    require(copyReview["ready"].toBool() && f.projects.applyEditSequenceVideoEffects(copyBase,copyValues,copyReview["confirmation"].toString())
        && f.sequence().videoTracks == saved.videoTracks,"independent motion edit changed original");
    require(f.projects.closeProject(),f.projects.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info,f.root.filePath("motion.sfpackage"),ProjectPackageContents{},&error)
        && ProjectPackageService::restorePackage(f.root.filePath("motion.sfpackage"),f.root.path(),&restored,&error),error);
    require(f.projects.openProject(restored.path) && f.projects.selectEpisode(saved.episodeId) && f.sequence().videoTracks == saved.videoTracks,"motion package lost data");
    f.apply(f.request("trackedMask")); require(f.projects.closeProject() && f.projects.openProject(restored.path),"tracked mask reopen");
    require(f.sequence().videoTracks[0].clips[0].effects[0].motion->settings.kind == FrameMotionKind::region,"tracked region not persisted");
    std::cout << "PASS motion evidence/corrections, confirmation, atomic rollback, undo/redo, reopen, independent copy and package\n";
}
void migration()
{
    Fixture f; f.apply(f.request("blur")); require(f.projects.closeProject(),f.projects.errorMessage()); QString before, history;
    database(f.dbPath,[&](auto& db) { before = scalar(db,"SELECT data_json FROM edit_sequence_versions"); history = scalar(db,"SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=59"); });
    const bool opened = f.projects.openProject(f.path); require(opened,f.projects.errorMessage());
    database(f.dbPath,[&](auto& db) { require(scalar(db,"PRAGMA user_version") == "64" && scalar(db,"SELECT data_json FROM edit_sequence_versions") == before
        && scalar(db,"SELECT data_json FROM edit_sequence_history") == history,"schema60 changed old filter JSON"); });
    const auto backups = QDir(f.path+"/backups/migrations").entryList({"before-schema-60-*.sqlite"},QDir::Files); require(backups.size() == 1,"missing schema59 backup");
    database(f.path+"/backups/migrations/"+backups[0],[&](auto& db) { require(scalar(db,"PRAGMA user_version") == "59"
        && scalar(db,"SELECT data_json FROM edit_sequence_versions") == before,"backup was not original schema59"); });
    std::cout << "PASS schema59/60 backups, schema61 upgrade and old JSON byte preservation\n";
}
void premature()
{
    for (int location = 0; location < 3; ++location) {
        Fixture f; f.apply(f.request()); const auto future = f.baseline()["sequence"].toMap();
        if (location > 0) require(f.projects.undoEditSequence(f.baseline()),"undo fixture");
        require(f.projects.closeProject(),"close fixture");
        database(f.dbPath,[&](auto& db) {
            if (location == 2) {
                auto history = QJsonDocument::fromJson(scalar(db,"SELECT data_json FROM edit_sequence_history").toUtf8()).object();
                QJsonArray old; for (const auto& entry : history["entries"].toArray()) if (entry.toObject()["sequence"].toObject()["formatVersion"].toInt() < 24) old.append(entry);
                history["entries"] = old; history["redoIds"] = QJsonArray{};
                write(db,"UPDATE edit_sequence_history SET data_json=?",QString::fromUtf8(QJsonDocument(history).toJson(QJsonDocument::Compact)));
                auto snapshot = QJsonDocument::fromJson(scalar(db,"SELECT snapshot_json FROM content_history WHERE scope_type='project' LIMIT 1").toUtf8()).object();
                snapshot["editSequences"] = QJsonArray{QJsonObject::fromVariantMap(future)};
                write(db,"UPDATE content_history SET snapshot_json=? WHERE scope_type='project'",QString::fromUtf8(QJsonDocument(snapshot).toJson(QJsonDocument::Compact)));
            } else sql(db,"DELETE FROM content_history WHERE scope_type='project'");
            sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=59");
        });
        const auto backups = QDir(f.path+"/backups/migrations").entryList(QDir::Files);
        require(!f.projects.openProject(f.path),"schema59 accepted future motion in content/history");
        database(f.dbPath,[&](auto& db) { require(scalar(db,"PRAGMA user_version") == "59","rejected migration changed schema"); });
        require(QDir(f.path+"/backups/migrations").entryList(QDir::Files) == backups,"future data wrote migration backup");
    }
    std::cout << "PASS premature motion rejected in current/undo/project history before migration writes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc,argv); QTemporaryDir settings; QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    try { transactions(); migration(); premature(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
