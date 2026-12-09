#include "../src/project/projectcontroller.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencediff.h"
#include "../src/project/sequencelocks.h"
#include "../src/project/sequencegroups.h"
#include "../src/project/sequencesubtitles.h"
#include "../src/project/projectpackageservice.h"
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
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray bytes(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action) {
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& statement) { QSqlQuery q(db); require(q.exec(statement) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QVariantMap graphicValues() {
    return {{"alignment", "center"}, {"bold", false}, {"color", "#FFFF0000"}, {"end", "50"}, {"fontFamily", ""},
        {"fontSize", .08}, {"height", 1.0}, {"kind", "rectangle"}, {"mode", "frames"}, {"name", "已确认片头"},
        {"start", "0"}, {"text", ""}, {"width", 1.0}, {"x", 0.0}, {"y", 0.0}};
}
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, path, dbPath, track, clip;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("剪辑锁定", {}, "series"), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
        path = c.currentProjectPath(); dbPath = path + "/project.sqlite";
        require(c.addEditSequenceTrack(snapshot(), "graphic", "标题轨"), c.errorMessage()); track = sequence().graphicTracks[0].id;
        require(c.saveEditSequenceGraphic(snapshot(), track, {}, graphicValues()), c.errorMessage()); clip = sequence().graphicTracks[0].clips[0].id;
    }
    QVariantMap snapshot() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() {
        EditSequenceDraft result; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &result, &error), error); return result;
    }
};
void modelAndCodec()
{
    Fixture f; auto original = f.sequence(); QString error;
    SequenceSource source{id(), QString(64, 'a'), id(), 0};
    SequenceVideoClip video; video.id = id(); video.shotId = id(); video.source = source; video.sourceFrameCount = 100; video.sourceOut = 50;
    original.videoTracks[0].clips.append(video);
    SequenceAudioClip audio; audio.id = id(); audio.source = source; audio.sourceSampleCount = 96000; audio.sourceOut = 96000;
    original.audioTracks[0].clips.append(audio);
    original.subtitleBindings.append({id(), id(), id(), QString(64, 'b'), 0, 1000, 0});
    require(validateEditSequence(original, &error), error);
    const auto digest = sequenceTimelineDigest(original);
    original.lockedIds = {video.id, original.audioTracks[0].id, f.clip, original.subtitleBindings[0].id};
    require(validateEditSequence(original, &error) && sequenceTimelineDigest(original) == digest, "locks invalidated subtitle mapping");
    QByteArray encoded; require(encodeEditSequence(original, &encoded, &error), error);
    auto object = QJsonDocument::fromJson(encoded).object(); require(object["formatVersion"] == 11, "locks not versioned");
    EditSequenceDraft parsed; require(decodeEditSequence(encoded, &parsed, &error) && parsed == original, "locks roundtrip lost identity");
    const auto reject = [&](QJsonObject bad) { parsed = original; require(!decodeEditSequence(QJsonDocument(bad).toJson(), &parsed, &error) && parsed == original, "bad lock JSON accepted"); };
    auto badJson = object; badJson["formatVersion"] = 10; reject(badJson);
    badJson = object; badJson.remove("lockedIds"); reject(badJson);
    for (const QJsonValue value : {QJsonValue(true), QJsonValue(QJsonArray{video.id, video.id}), QJsonValue(QJsonArray{id()}), QJsonValue(QJsonArray{7})}) {
        badJson = object; badJson["lockedIds"] = value; reject(badJson);
    }
    auto candidate = original; candidate.videoTracks[0].clips[0].startFrame = 10;
    candidate.graphicTracks[0].clips[0].end = {3, 1};
    require(sequenceLockedChanges(original, candidate).contains(video.id) && sequenceLockedChanges(original, candidate).contains(f.clip)
        && !validateSequenceLockedEdit(original, candidate, &error), "batch changes escaped locks");
    candidate = original; candidate.audioTracks[0].clips[0].gainDb = -3;
    require(!validateSequenceLockedEdit(original, candidate, &error), "track lock did not protect gain");
    candidate = original; candidate.subtitleBindings[0].visible = false;
    require(!validateSequenceLockedEdit(original, candidate, &error), "subtitle lock ignored");
    candidate = original;
    require(!setSequenceSubtitlePresentation(&candidate, original.subtitleBindings[0].id, false, 0, &error)
        && candidate == original, "subtitle presentation API escaped lock");
    candidate = original; candidate.videoTracks[0].visible = false;
    require(!validateSequenceLockedEdit(original, candidate, &error), "clip lock did not protect parent visibility");
    candidate = original; candidate.width = 640;
    require(!validateSequenceLockedEdit(original, candidate, &error), "format change escaped lock");
    candidate = original; candidate.lockedIds.clear(); candidate.videoTracks[0].clips[0].startFrame = 5;
    require(!validateSequenceLockedEdit(original, candidate, &error), "unlock and move accepted together");
    candidate = original; candidate.lockedIds.clear(); require(validateSequenceLockedEdit(original, candidate, &error), error);
    auto unlocked = candidate; candidate.name = "独立名称";
    require(validateSequenceLockedEdit(unlocked, candidate, &error), error);
    auto clips = original.videoTracks[0].clips; clips[0].startFrame = 1; candidate = original;
    require(!replaceSequenceVideoClips(&candidate, original.revisionId, original.videoTracks[0].id, clips, &error) && candidate == original, "replace API escaped locks");
    require(!compareSequenceContents(unlocked, original).isEmpty(), "lock differences missing");
    std::cout << "PASS typed locks, per-track/clip/subtitle protection, batch refusal, no silent unlock, exact digest and strict codec\n";
}
void transactionsAndHistory()
{
    Fixture f; auto& c = f.c; const auto before = f.sequence(); const auto history = c.editSequenceHistory(f.snapshot());
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER lock_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.setEditSequenceLocked(f.snapshot(), f.clip, true) && f.sequence() == before && c.editSequenceHistory(f.snapshot()) == history, "failed lock consumed content/history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER lock_failure"); });
    }
    const auto stale = f.snapshot(); require(c.setEditSequenceLocked(stale, f.clip, true), c.errorMessage());
    require(!c.setEditSequenceLocked(stale, f.clip, false) && !c.setEditSequenceLocked(f.snapshot(), id(), false), "stale/unknown unlock accepted");
    const auto locked = f.sequence(); const auto lockedHistory = c.editSequenceHistory(f.snapshot()); const auto lockedEntry = lockedHistory["currentId"].toString();
    auto values = graphicValues(); values["end"] = "60";
    require(!c.saveEditSequenceGraphic(f.snapshot(), f.track, f.clip, values)
        && !c.removeEditSequenceClip(f.snapshot(), f.clip, true) && !c.removeEditSequenceTrack(f.snapshot(), f.track, true)
        && !c.changeEditSequenceTrack(f.snapshot(), f.track, "标题轨", false)
        && f.sequence() == locked && c.editSequenceHistory(f.snapshot()) == lockedHistory, "locked edit partially saved");
    const QVariantMap format{{"width", 640}, {"height", 360}, {"channels", 2}, {"rateNumerator", 25}, {"rateDenominator", 1}};
    require(!c.previewEditSequenceFormat(f.snapshot(), format)["ready"].toBool() && !c.changeEditSequenceFormat(f.snapshot(), format, true), "locked format accepted");
    require(c.undoEditSequence(f.snapshot()) && f.sequence().lockedIds.isEmpty(), c.errorMessage());
    require(c.redoEditSequence(f.snapshot()) && f.sequence().lockedIds == locked.lockedIds, c.errorMessage());
    const auto copy = c.copyEditSequence(f.snapshot(), "独立副本"); require(!copy.isEmpty(), c.errorMessage());
    require(c.setEditSequenceLocked(f.snapshot(), f.clip, false) && c.saveEditSequenceGraphic(f.snapshot(), f.track, f.clip, values), c.errorMessage());
    require(c.editSequenceSnapshot(copy)["sequence"].toMap()["lockedIds"].toList().contains(f.clip), "copy lock changed with original");
    require(c.restoreEditSequenceHistory(f.snapshot(), lockedEntry, true) && f.sequence().lockedIds == locked.lockedIds
        && f.sequence().graphicTracks == locked.graphicTracks, c.errorMessage());
    require(c.closeProject() && c.openProject(f.path) && f.sequence().lockedIds == locked.lockedIds, c.errorMessage());
    require(c.setEditSequenceLocked(f.snapshot(), f.track, true), c.errorMessage());
    auto report = c.editSequenceLocks(f.snapshot()); bool inherited = false;
    for (const auto& row : report["items"].toList()) if (row.toMap()["id"] == f.clip) inherited = row.toMap()["inherited"].toBool();
    require(inherited && c.setEditSequenceLocked(f.snapshot(), f.clip, false), "parent lock not reported");
    require(!c.saveEditSequenceGraphic(f.snapshot(), f.track, f.clip, values), "self unlock escaped track protection");
    std::cout << "PASS atomic lock writes/history, stale scope, editing barriers, independent copies, undo/redo, restoration and reopen\n";
}
void reusePackagesAndMigration()
{
    Fixture f; auto& c = f.c; QString error;
    require(c.setEditSequenceLocked(f.snapshot(), f.track, true) && c.setEditSequenceLocked(f.snapshot(), f.clip, true), c.errorMessage());
    require(c.saveEditSequenceGroup(f.snapshot(), {}, {{"name", "锁定单元"}, {"kind", "custom"}, {"sourceId", ""}, {"memberIds", QVariantList{f.clip}}}, true), c.errorMessage());
    const auto group = f.sequence().groups[0].id;
    require(c.previewReuseEditSequenceGroup(f.snapshot(), f.version, group, "50")["ready"].toBool()
        && c.applyReuseEditSequenceGroup(f.snapshot(), f.version, group, "50", true), c.errorMessage());
    auto sequence = f.sequence(); require(sequence.lockedIds.contains(sequence.graphicTracks[1].id)
        && sequence.lockedIds.contains(sequence.graphicTracks[1].clips[0].id), "reused unit lost lock identity");
    ProjectInfo info; ProjectDraft draft; require(c.captureEditSequence(f.snapshot(), &info, &draft, &error), error);
    const auto episode = c.currentEpisodeId(); require(c.duplicateEpisode(episode), c.errorMessage());
    QElapsedTimer timer; timer.start();
    while (c.saveStatus() != "saved" && c.saveStatus() != "failed" && timer.elapsed() < 10000) QCoreApplication::processEvents();
    require(c.saveStatus() == "saved", c.errorMessage());
    const auto episodeCopy = c.editSequenceSnapshot(c.editSequences()[0].toMap()["versionId"].toString())["sequence"].toMap();
    require(!episodeCopy["lockedIds"].toList().contains(f.clip) && episodeCopy["lockedIds"].toList().size() == sequence.lockedIds.size(), "episode copy retained old locked IDs");
    require(c.closeProject(), c.errorMessage()); const auto package = f.root.filePath("locked.sfpackage"); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, package, {}, &error) && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error), error);
    require(c.openProject(restored.path), c.errorMessage());
    // 当前分集选择可能不同，原版本仍可按稳定身份查看。
    require(c.closeProject(), c.errorMessage());
    database(restored.path + "/project.sqlite", [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=46"); });
    const auto futureBytes = bytes(restored.path + "/project.sqlite");
    require(!c.openProject(restored.path) && bytes(restored.path + "/project.sqlite") == futureBytes, "future lock allowed in v46");
    Fixture old; require(old.c.closeProject(), old.c.errorMessage()); QString content, history;
    database(old.dbPath, [&](auto& db) { content = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=46"); });
    require(old.c.openProject(old.path) && old.c.closeProject(), old.c.errorMessage());
    database(old.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "lock migration rewrote legacy snapshots"); });
    require(QDir(old.path + "/backups/migrations").entryList({"before-schema-47-*.sqlite"}, QDir::Files).size() == 1, "lock migration backup missing");
    std::cout << "PASS independent reuse/episode remapping, packages, future lock refusal and byte-preserving migration backup\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { modelAndCodec(); transactionsAndHistory(); reusePackagesAndMigration(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
