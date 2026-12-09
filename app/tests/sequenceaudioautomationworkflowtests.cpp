#include "../src/project/projectcontroller.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequenceaudioautomationcodec.h"
#include "../src/project/sequenceaudioeffectcodec.h"
#include "../src/project/sequenceaudioautomationplan.h"
#include "../src/project/sequencecut.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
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

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action)
{
    const auto name = QUuid::createUuid().toString();
    { auto db = QSqlDatabase::addDatabase("QSQLITE",name); db.setDatabaseName(path); require(db.open(),db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement),q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement)
{ QSqlQuery q(db); require(q.exec(statement) && q.next(),q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly),f.errorString()); return f.readAll(); }
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, track, path, dbPath;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("声音自动化",{},"series"),c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(),"混音版本","中文",25,1,320,180);
        require(!version.isEmpty() && c.addEditSequenceTrack(snapshot(),"audio","对白"),c.errorMessage());
        track = sequence().audioTracks[0].id; path = c.currentProjectPath(); dbPath = path + "/project.sqlite";
    }
    QVariantMap snapshot() const { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() const {
        EditSequenceDraft result; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(),&result,&error),error); return result;
    }
    QVariantMap request() const {
        media::AudioEnvelope envelope; envelope.gainDb.keys = {{0,-12},{48000,0,media::AudioEnvelopeInterpolation::Smooth}};
        envelope.balance.value = -.25; envelope.fadeIn = media::AudioFadeRange{0,12000}; envelope.fadeOut = media::AudioFadeRange{72000,96000};
        auto equalizer = defaultSequenceAudioEffect("eqLow",QUuid::createUuid().toString(QUuid::WithoutBraces));
        equalizer.parameters["gainDb"] = 6;
        auto limiter = defaultSequenceAudioEffect("limiter",QUuid::createUuid().toString(QUuid::WithoutBraces));
        return {{"targetId",track},{"envelope",audioEnvelopeJson(envelope).toVariantMap()},
            {"effects",sequenceAudioEffectsJson({equalizer,limiter}).toVariantList()}};
    }
    void save(const QVariantMap& values) {
        const auto preview = c.previewSequenceAudioAutomation(snapshot(),values); require(preview["canApply"].toBool(),preview["error"].toString());
        require(c.applySequenceAudioAutomation(snapshot(),values,preview["confirmation"].toString()),c.errorMessage());
    }
};
void transactions()
{
    Fixture f; auto& c = f.c; const auto before = f.sequence(); const auto baseline = f.snapshot(); auto values = f.request();
    const auto report = c.editSequenceAudioAutomation(baseline);
    require(report["ready"].toBool() && report["targets"].toList().size() == 2
        && report["targets"].toList()[0].toMap()["id"].toString() == f.track,
        QString("audio targets missing or reordered (ready=%1 count=%2 first=%3 expected=%4 error=%5)")
            .arg(report["ready"].toBool()).arg(report["targets"].toList().size())
            .arg(report["targets"].toList().value(0).toMap()["id"].toString(),f.track,report["error"].toString()));
    const auto review = c.previewSequenceAudioAutomation(baseline,values), history = c.editSequenceHistory(baseline);
    require(review["canApply"].toBool() && f.sequence() == before,review["error"].toString());
    for (const auto* table : {"edit_sequence_versions","edit_sequence_history"}) {
        database(f.dbPath,[&](auto& db) { sql(db,QString("CREATE TRIGGER audio_save_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applySequenceAudioAutomation(baseline,values,review["confirmation"].toString()) && f.sequence() == before
            && c.editSequenceHistory(baseline) == history,"failed save consumed audio history");
        database(f.dbPath,[](auto& db) { sql(db,"DROP TRIGGER audio_save_failure"); });
    }
    auto altered = values; auto envelope = altered["envelope"].toMap(); envelope["enabled"] = false; altered["envelope"] = envelope;
    require(!c.applySequenceAudioAutomation(baseline,altered,review["confirmation"].toString()),"changed parameters reused confirmation");
    f.save(values); const auto saved = f.sequence(); QByteArray encoded; QString error; EditSequenceDraft decoded;
    require(encodeEditSequence(saved,&encoded,&error) && QJsonDocument::fromJson(encoded)["formatVersion"] == 29
        && decodeEditSequence(encoded,&decoded,&error) && decoded == saved,error);
    require(saved.audioTracks[0].effects.size() == 2 && saved.audioTracks[0].effects[0].kind == "eqLow"
        && saved.audioTracks[0].effects[0].parameters.value("gainDb") == 6
        && saved.audioTracks[0].effects[1].parameters.value("attackMs") == 5
        && saved.audioTracks[0].effects[1].parameters.value("releaseMs") == 50,"processor stack not retained in format 29");
    auto oldAudio = QJsonDocument::fromJson(encoded).object(); oldAudio["formatVersion"] = 28;
    auto oldTracks = oldAudio["audioTracks"].toArray(); auto oldTrack = oldTracks[0].toObject();
    auto oldEffects = oldTrack["effects"].toArray(); auto oldLimiter = oldEffects[1].toObject();
    auto oldParameters = oldLimiter["parameters"].toObject(); oldParameters["knee"] = .25;
    oldParameters.remove("attackMs"); oldParameters.remove("releaseMs"); oldLimiter["parameters"] = oldParameters;
    oldEffects[1] = oldLimiter; oldTrack["effects"] = oldEffects; oldTracks[0] = oldTrack; oldAudio["audioTracks"] = oldTracks;
    require(decodeEditSequence(QJsonDocument(oldAudio).toJson(),&decoded,&error)
        && decoded.audioTracks[0].effects[1].parameters.value("attackMs") == 5
        && decoded.audioTracks[0].effects[1].parameters.value("releaseMs") == 50,error);
    auto legacy = QJsonDocument::fromJson(encoded).object(); legacy["formatVersion"] = 26;
    require(!decodeEditSequence(QJsonDocument(legacy).toJson(),&decoded,&error) && decoded == saved,"old format accepted audio automation");
    auto invalid = values; envelope = values["envelope"].toMap(); envelope["offsetSamples"] = "1"; invalid["envelope"] = envelope;
    require(!c.previewSequenceAudioAutomation(f.snapshot(),invalid)["ready"].toBool(),"user changed track time basis");
    envelope = values["envelope"].toMap(); envelope["balance"] = QVariantMap{{"value",2},{"keys",QVariantList{}}}; invalid["envelope"] = envelope;
    require(!c.previewSequenceAudioAutomation(f.snapshot(),invalid)["ready"].toBool(),"out-of-range balance accepted");
    require(c.undoEditSequence(f.snapshot()) && f.sequence().audioTracks == before.audioTracks && c.redoEditSequence(f.snapshot())
        && f.sequence().audioTracks == saved.audioTracks,"audio undo/redo changed envelope");
    const auto current = f.sequence(); require(c.closeProject() && c.openProject(f.path) && f.sequence() == current,"audio reopen failed");
    require(!c.applySequenceAudioAutomation(baseline,values,review["confirmation"].toString()),"stale window saved audio");
    const auto copy = c.copyEditSequence(f.snapshot(),"独立混音副本"); require(!copy.isEmpty(),c.errorMessage());
    const auto copyBefore = c.editSequenceSnapshot(copy)["sequence"];
    require(c.setEditSequenceLocked(f.snapshot(),f.track,true),c.errorMessage());
    require(c.editSequenceAudioAutomation(f.snapshot())["targets"].toList()[0].toMap()["locked"].toBool()
        && !c.previewSequenceAudioAutomation(f.snapshot(),altered)["ready"].toBool(),"locked track accepted audio edit");
    require(c.setEditSequenceLocked(f.snapshot(),f.track,false),c.errorMessage());
    f.save(altered); require(!f.sequence().audioTracks[0].automation->enabled,"disable lost parameters");
    require(c.editSequenceSnapshot(copy)["sequence"] == copyBefore,"audio edit leaked to independent version");
    ProjectInfo info; ProjectDraft draft; require(c.captureEditSequence(f.snapshot(),&info,&draft,&error),error);
    const auto packaged = f.sequence(); require(c.closeProject(),c.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info,f.root.filePath("audio.sfpackage"),ProjectPackageContents{},&error)
        && ProjectPackageService::restorePackage(f.root.filePath("audio.sfpackage"),f.root.path(),&restored,&error)
        && c.openProject(restored.path) && f.sequence() == packaged,error+c.errorMessage());
    values["envelope"] = QVariant{}; f.save(values); require(!f.sequence().audioTracks[0].automation,"clear left envelope");
    require(c.closeProject(),c.errorMessage());
    std::cout << "PASS audio save rollback, confirmation, processor stack codec, locks, undo/redo, reopen, copy, package, disable and clear\n";
}
void clipPlans()
{
    Fixture f; auto source = f.sequence(); SequenceAudioClip clip;
    const auto id = [] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    clip.id = id(); clip.source = {id(),QString(64,'a'),id(),0}; clip.sourceSampleRate = 44100;
    clip.sourceSampleCount = 88200; clip.sourceIn = 37; clip.sourceOut = 44137; clip.startSample = 11;
    source.audioTracks[0].clips.append(clip); QString error; EditSequenceDraft planned;
    media::AudioEnvelope envelope; envelope.gainDb.value = -6;
    require(planSequenceAudioAutomation(source,clip.id,envelope,&planned,&error),error);
    require(planned.audioTracks[0].clips[0].automation->sourceAnchor == media::FrameBoundary{37,44100},"clip lost fractional source anchor");
    const auto sentinel = planned; source.lockedIds = {clip.id};
    require(!planSequenceAudioAutomation(source,source.audioTracks[0].id,envelope,&planned,&error) && planned == sentinel,
        "track automation changed a locked clip or failed output");
    require(!planSequenceAudioAutomation(source,clip.id,envelope,&planned,&error),"locked clip accepted automation");
    source = sentinel; SequenceCutPlan split, unchanged;
    require(planSequenceCut(source,{"split",clip.id,{},24012},&split,&error),error);
    split.sequence.audioTracks[0].clips[1].automation->envelope.balance.value = .5; unchanged.sequence = sentinel;
    require(!planSequenceCut(split.sequence,{"merge",clip.id,split.sequence.audioTracks[0].clips[1].id,0},&unchanged,&error)
        && unchanged.sequence == sentinel,"merge discarded different audio curves");
    envelope.offsetSamples = 1;
    require(!planSequenceAudioAutomation(source,clip.id,envelope,&planned,&error),"clip accepted a second time offset");
    require(f.c.closeProject(),f.c.errorMessage());
    std::cout << "PASS fractional clip setup, locked clip/track propagation, distinct-curve merge rejection and phase protection\n";
}
void migration()
{
    Fixture f; require(f.c.closeProject(),f.c.errorMessage()); QString old,history;
    database(f.dbPath,[&](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=62"); old=scalar(db,"SELECT data_json FROM edit_sequence_versions"); history=scalar(db,"SELECT data_json FROM edit_sequence_history"); });
    require(f.c.openProject(f.path) && f.c.closeProject(),f.c.errorMessage());
    database(f.dbPath,[&](auto& db) { require(scalar(db,"PRAGMA user_version") == "64" && scalar(db,"SELECT data_json FROM edit_sequence_versions") == old
        && scalar(db,"SELECT data_json FROM edit_sequence_history") == history,"audio migration rewrote old JSON"); });
    const auto backups = QDir(f.path+"/backups/migrations").entryList({"before-schema-63-*.sqlite"},QDir::Files);
    require(backups.size() == 1,"audio migration backup missing");
    database(f.path+"/backups/migrations/"+backups[0],[&](auto& db) { require(scalar(db,"PRAGMA user_version") == "62"
        && scalar(db,"SELECT data_json FROM edit_sequence_versions") == old,"migration backup changed original"); });
    require(f.c.openProject(f.path),f.c.errorMessage()); f.save(f.request()); require(f.c.closeProject(),f.c.errorMessage());
    database(f.dbPath,[](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=62"); }); auto before = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == before,"premature current automation accepted");
    database(f.dbPath,[](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=63"); });
    require(f.c.openProject(f.path) && f.c.undoEditSequence(f.snapshot()) && f.c.closeProject(),f.c.errorMessage());
    database(f.dbPath,[](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db,"PRAGMA user_version=62"); }); before = bytes(f.dbPath);
    require(!f.c.openProject(f.path) && bytes(f.dbPath) == before,"premature historical automation accepted");
    std::cout << "PASS schema62 backup, schema63 upgrade, original JSON and future current/history rejection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc,argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.path());
    try { transactions(); clipPlans(); migration(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
