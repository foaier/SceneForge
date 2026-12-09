#include "../src/project/projectcontroller.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencesyncplan.h"
#include "../src/project/sequencesync.h"
#include "../src/project/sequencesyncpoint.h"
#include "../src/project/sequencemove.h"
#include "../src/project/sequencefineedit.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequencegroups.h"
#include "../src/project/sequencesubtitles.h"
#include "../src/project/editsequencestructure.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QJsonArray>
#include <QJsonDocument>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QUuid>
#include <functional>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action) {
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
EditSequenceDraft sample() {
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "同步样例"; s.language = "中文"; s.frameRate = {25, 1};
    SequenceVideoClip v; v.id = id(); v.source = {id(), QString(64, 'a'), id(), 0};
    v.sourceRate = {25, 1}; v.sourceFrameCount = 500; v.sourceIn = 50; v.sourceOut = 150; v.startFrame = 50;
    s.videoTracks = {{id(), "画面", true, {v}}};
    SequenceAudioClip a; a.id = id(); a.source = {id(), QString(64, 'b'), id(), 0};
    a.sourceSampleRate = 44100; a.sourceSampleCount = 441000; a.sourceIn = 44100; a.sourceOut = 220500; a.startSample = 96000;
    s.audioTracks = {{id(), "声音", false, {a}}};
    s.subtitleBindings = {{id(), id(), id(), QString(64, 'c'), 1000, 5000, 96000}};
    SequenceGraphicClip g; g.id = id(); g.name = "标题"; g.kind = "rectangle"; g.start = {2, 1}; g.end = {6, 1};
    s.graphicTracks = {{id(), "图形", true, {g}}};
    QString error; require(validateEditSequence(s, &error), error); return s;
}
QStringList ids(const EditSequenceDraft& s) { QStringList result; for (const auto& item : sequenceMoveItems(s)) result.append(item.id); return result; }
EditSequenceDraft grouped(EditSequenceDraft s) {
    SequenceSyncPlan plan; QString error;
    require(planSequenceSynchronization(s, {"create", {}, "音画字幕", s.audioTracks[0].clips[0].id, ids(s)}, &plan, &error), error);
    require(sequenceTimelineDigest(plan.sequence) == sequenceTimelineDigest(s), "sync metadata invalidated unchanged subtitle timing");
    return plan.sequence;
}
bool aligned(const EditSequenceDraft& s) {
    for (const auto& state : sequenceSyncStates(s, s.syncGroups[0])) if (state.status != "aligned") return false;
    return true;
}
void exactAndFailure() {
    require(sequenceSyncUnits({1, 96000}, 48000, 1) == 1 && sequenceSyncUnits({-1, 96000}, 48000, 1) == 0, "half sample rounding");
    require(sequenceSyncUnits({1001, 60000}, 48000, 1) == 801 && sequenceSyncUnits({-1001, 60000}, 48000, 1) == -801, "mixed rate rounding");
    const SequenceSyncPoint earliest{{-86400, 1}, {86400, 1}}, latest{{86400, 1}, {0, 1}};
    require(subtractSequenceSyncDeltas(sequenceSyncDelta(earliest, latest), sequenceSyncDelta(latest, earliest))
        == SequenceSyncDelta{518400, 1}, "relative signed origins exceeded intermediate range");
    require(sequenceSyncSourceTime(7, 44100, -3) == media::FrameBoundary{97, 1008000}, "exact native rate source time");
    for (const auto value : {std::numeric_limits<qint64>::min(), std::numeric_limits<qint64>::max()}) {
        bool threw = false; try { (void)sequenceSyncSourceTime(1, 48000, value); } catch (const std::exception&) { threw = true; }
        require(threw, "unbounded source offset accepted");
    }
    auto s = grouped(sample()); require(aligned(s), "new baseline not aligned");
    const auto video = s.videoTracks[0].clips[0].id, audio = s.audioTracks[0].clips[0].id;
    SequenceFineEditPlan edit; QString error;
    require(planSequenceFineEdit(s, {"trim", video, "in", 5, {}}, &edit, &error), error);
    require(aligned(edit.sequence), "normal video trim falsely reported drift");
    const auto videoTrimmed = edit.sequence;
    require(planSequenceFineEdit(videoTrimmed, {"trim", audio, "in", 480, {}}, &edit, &error), error);
    require(aligned(edit.sequence), "normal 44.1 kHz audio trim falsely reported drift");
    require(planSequenceFineEdit(s, {"slip", video, {}, 5, {}}, &edit, &error), error);
    require(!aligned(edit.sequence), "video content slip missed");
    SequenceSyncPlan sync;
    require(planSequenceSynchronization(edit.sequence, {"resync", s.syncGroups[0].id, {}, audio, {}}, &sync, &error), error);
    require(aligned(sync.sequence) && sync.sequence.videoTracks[0].clips[0].startFrame == 55, "resync did not restore source clock");
    require(sync.sequence.videoTracks[0].clips[0].sourceIn == edit.sequence.videoTracks[0].clips[0].sourceIn
        && sequenceVideoFrameCount(sync.sequence.videoTracks[0].clips[0], s.frameRate) == sequenceVideoFrameCount(edit.sequence.videoTracks[0].clips[0], s.frameRate), "resync changed source or duration");
    const auto preserved = sync.sequence;
    auto broken = edit.sequence; broken.videoTracks[0].clips[0].source.sha256 = QString(64, 'd');
    require(!planSequenceSynchronization(broken, {"resync", s.syncGroups[0].id, {}, audio, {}}, &sync, &error) && sync.sequence == preserved, "replaced source auto rebased");
    broken = edit.sequence; broken.videoTracks[0].clips.clear();
    require(validateEditSequence(broken, &error), error);
    require(!planSequenceSynchronization(broken, {"resync", s.syncGroups[0].id, {}, audio, {}}, &sync, &error) && sync.sequence == preserved, "missing source partially resynced");
    broken = edit.sequence; broken.lockedIds = {video};
    require(!planSequenceSynchronization(broken, {"resync", s.syncGroups[0].id, {}, audio, {}}, &sync, &error) && sync.sequence == preserved, "locked content moved");
    std::cout << "PASS exact source clocks, normal trims, content slip, explicit recovery and atomic source/missing/lock failures\n";
}
void roundingAndRebase() {
    auto initial = sample(); initial.frameRate = {60000, 1001}; auto s = grouped(initial); QString error; SequenceSyncPlan sync;
    require(planSequenceSynchronization(s, {"unlink", s.syncGroups[0].id, {}, {}, {}}, &sync, &error), error);
    const auto video = s.videoTracks[0].clips[0].id; SequenceMovePlan move;
    require(planSequenceMove(sync.sequence, {video}, 1, &move, &error), error);
    require(planSequenceSynchronization(move.sequence, {"resync", s.syncGroups[0].id, {}, video, {}}, &sync, &error), error);
    const auto states = sequenceSyncStates(sync.sequence, sync.sequence.syncGroups[0]);
    require(states[1].status == "drifted" && states[1].drift == SequenceSyncDelta{1, 240000}, "fractional sample residual falsely marked aligned");
    require(sync.notices.join('\n').contains("1/240000"), "exact residual not disclosed");
    const auto once = sync.sequence;
    require(planSequenceSynchronization(once, {"resync", s.syncGroups[0].id, {}, video, {}}, &sync, &error) && sync.sequence == once, "repeated resync accumulated rounding");
    auto changed = once; changed.audioTracks[0].clips[0].source.sha256 = QString(64, 'd');
    require(planSequenceSynchronization(changed, {"rebase", s.syncGroups[0].id, "重新确认", video, ids(changed)}, &sync, &error) && aligned(sync.sequence), error);
    const auto preserved = sync.sequence;
    require(!planSequenceSynchronization(changed, {"create", {}, "重复组", video, ids(changed)}, &sync, &error) && sync.sequence == preserved, "conflicting group membership accepted");
    auto bounds = sample(); bounds.videoTracks[0].clips[0].startFrame = 0; bounds = grouped(bounds);
    bounds.audioTracks[0].clips[0].startSample = 0;
    require(!planSequenceSynchronization(bounds, {"resync", bounds.syncGroups[0].id, {}, bounds.audioTracks[0].clips[0].id, {}}, &sync, &error)
        && sync.sequence == preserved, "negative placement partially applied");
    QByteArray bytes; require(encodeEditSequence(preserved, &bytes, &error), error); auto json = QJsonDocument::fromJson(bytes).object();
    auto groups = json["syncGroups"].toArray(); auto group = groups[0].toObject(); group["linked"] = 1; groups[0] = group; json["syncGroups"] = groups;
    EditSequenceDraft parsed = preserved;
    require(!decodeEditSequence(QJsonDocument(json).toJson(), &parsed, &error) && parsed == preserved, "wrong field type accepted or output changed");
    std::cout << "PASS fractional-frame/sample residual, stable repeated resync, explicit source rebase and atomic boundary/codec failures\n";
}
void linkageAndCopies() {
    auto s = grouped(sample()); const auto all = ids(s); QString error; SequenceMovePlan move;
    require(planSequenceMove(s, {all[0]}, 5, &move, &error), error);
    require(move.moved == 4 && aligned(move.sequence), "linked move did not move whole group");
    auto locked = s; locked.lockedIds = {s.audioTracks[0].id};
    require(planSequenceMove(locked, {all[0]}, 5, &move, &error) && move.moved == 0 && move.skipped == 4 && move.sequence == locked, "partial locked group moved");
    auto missing = s; missing.videoTracks[0].clips.clear();
    require(planSequenceMove(missing, {all[1]}, 5, &move, &error) && move.moved == 0 && move.skipped == 3, "partial missing group moved");
    SequenceSyncPlan sync;
    require(planSequenceSynchronization(s, {"unlink", s.syncGroups[0].id, {}, {}, {}}, &sync, &error), error);
    require(sync.sequence.syncGroups[0].members == s.syncGroups[0].members, "unlink lost baseline");
    require(planSequenceMove(sync.sequence, {all[0]}, 5, &move, &error) && move.moved == 1 && !aligned(move.sequence), "unlinked independent move missing drift");
    require(planSequenceSynchronization(move.sequence, {"resync", s.syncGroups[0].id, {}, all[1], {}}, &sync, &error) && aligned(sync.sequence), error);
    require(!sync.sequence.syncGroups[0].linked, "resync silently enabled linkage");
    SequenceCutPlan cut;
    require(planSequenceCut(s, {"split", all[0], {}, 100}, &cut, &error), error);
    require(cut.sequence.syncGroups[0].members.size() == 5 && aligned(cut.sequence), "split lost baseline or introduced drift");
    const auto right = cut.sequence.videoTracks[0].clips[1].id;
    require(planSequenceCut(cut.sequence, {"merge", all[0], right, 0}, &cut, &error)
        && cut.sequence.syncGroups[0].members.size() == 4 && aligned(cut.sequence), error);
    s.groups = {{id(), id(), "完整单元", "custom", {}, all}};
    auto target = sample(); EditSequenceDraft copy; QStringList notices;
    require(reuseSequenceGroup(s, s.groups[0].id, target, 200, &copy, &notices, &error), error);
    require(copy.syncGroups.size() == 1 && copy.syncGroups[0].id != s.syncGroups[0].id && aligned(copy), "complete group reuse lost sync");
    for (const auto& member : copy.syncGroups[0].members) require(!all.contains(member.contentId), "reused group shares content identity");
    s.groups[0].memberIds.removeLast();
    require(reuseSequenceGroup(s, s.groups[0].id, target, 200, &copy, &notices, &error) && copy.syncGroups.isEmpty(), "partial group copied dangling sync");
    QByteArray bytes; require(encodeEditSequence(sync.sequence, &bytes, &error), error);
    EditSequenceDraft decoded; require(decodeEditSequence(bytes, &decoded, &error) && decoded == sync.sequence, error);
    auto json = QJsonDocument::fromJson(bytes).object(); require(json["formatVersion"] == 14, "sync not versioned");
    json["formatVersion"] = 13; require(!decodeEditSequence(QJsonDocument(json).toJson(), &decoded, &error), "old format accepted future fields");
    auto malformed = sync.sequence; malformed.syncGroups[0].members.append(malformed.syncGroups[0].members[0]);
    require(!validateEditSequence(malformed, &error), "duplicate membership accepted");
    malformed = sync.sequence; malformed.syncGroups[0].members[0].contentId = malformed.videoTracks[0].id;
    require(!validateEditSequence(malformed, &error), "track treated as missing content");
    ProjectDraft draft; draft.editSequences = {s};
    const auto targetEpisode = id(), subtitle = id();
    copyEpisodeEditSequences(&draft, s.episodeId, targetEpisode, {}, {}, {}, {}, {{s.subtitleBindings[0].trackId, subtitle}}, {}, {});
    require(draft.editSequences.size() == 2 && aligned(draft.editSequences[1])
        && draft.editSequences[1].syncGroups[0].members.last().sourceKey != s.syncGroups[0].members.last().sourceKey,
        "copied subtitle identity was not rekeyed without losing time baseline");
    auto invalidSource = s; invalidSource.subtitleBindings[0].trackRevisionId = id(); draft.editSequences = {invalidSource};
    copyEpisodeEditSequences(&draft, s.episodeId, targetEpisode, {}, {}, {}, {}, {{s.subtitleBindings[0].trackId, subtitle}}, {}, {});
    require(sequenceSyncStates(draft.editSequences[1], draft.editSequences[1].syncGroups[0]).last().status == "source-changed",
        "episode copy silently accepted an already changed subtitle source");
    std::cout << "PASS linked/unlinked movement, whole-group protection, split/merge, full/partial reuse and strict persistence\n";
}
QVariantMap graphicValues(int start) {
    return {{"alignment", "center"}, {"bold", false}, {"color", "#FFFF0000"}, {"end", QString::number(start + 50)}, {"fontFamily", ""},
        {"fontSize", .08}, {"height", 1.0}, {"kind", "rectangle"}, {"mode", "frames"}, {"name", "同步样例"},
        {"start", QString::number(start)}, {"text", ""}, {"width", 1.0}, {"x", 0.0}, {"y", 0.0}};
}
QVariantMap request(const QString& operation, const QString& group, const QStringList& members = {}, const QString& reference = {}, const QString& name = {})
{ return {{"operation", operation}, {"groupId", group}, {"memberIds", members}, {"referenceId", reference}, {"name", name}}; }
void transactionsAndMigration() {
    QTemporaryDir root; ProjectController c; QString error;
    require(c.setLibraryRoot(root.path()) && c.createProject("同步事务", {}, "series"), c.errorMessage());
    const auto version = c.createEditSequence(c.editSequenceSnapshot(), "剪辑", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
    const auto snapshot = [&] { return c.editSequenceSnapshot(version); };
    const auto sequence = [&] { EditSequenceDraft s; require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &s, &error), error); return s; };
    require(c.addEditSequenceTrack(snapshot(), "graphic", "标题"), c.errorMessage()); const auto track = sequence().graphicTracks[0].id;
    require(c.saveEditSequenceGraphic(snapshot(), track, {}, graphicValues(25)) && c.saveEditSequenceGraphic(snapshot(), track, {}, graphicValues(100)), c.errorMessage());
    const auto original = sequence(); const auto path = c.currentProjectPath(), dbPath = path + "/project.sqlite";
    require(c.closeProject(), c.errorMessage()); QString legacy, history;
    database(dbPath, [&](auto& db) { legacy = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=49"); });
    require(c.openProject(path), c.errorMessage());
    database(dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == legacy
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "migration rewrote old JSON"); });
    require(QDir(path + "/backups/migrations").entryList({"before-schema-50-*.sqlite"}, QDir::Files).size() == 1, "backup missing");
    auto baseline = snapshot(); const auto values = request("create", {}, ids(original), ids(original)[0], "标题同步");
    const auto initialHistory = c.editSequenceHistory(baseline); auto preview = c.previewEditSequenceSynchronization(baseline, values);
    require(preview["ready"].toBool() && preview["canApply"].toBool() && sequence() == original && c.editSequenceHistory(baseline) == initialHistory, "preview changed project");
    const auto key = preview["confirmation"].toString(); auto changed = values; changed["name"] = "changed";
    require(!c.applyEditSequenceSynchronization(baseline, values, {}) && !c.applyEditSequenceSynchronization(baseline, changed, key), "unconfirmed/changed request applied");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER sync_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applyEditSequenceSynchronization(baseline, values, key) && sequence() == original && c.editSequenceHistory(snapshot()) == initialHistory, "failed save changed content/history");
        database(dbPath, [](auto& db) { sql(db, "DROP TRIGGER sync_failure"); });
    }
    require(c.applyEditSequenceSynchronization(baseline, values, key), c.errorMessage()); const auto saved = sequence();
    require(saved.syncGroups.size() == 1 && c.editSequenceSynchronization(snapshot())["groups"].toList().size() == 1, "group not reported");
    require(c.undoEditSequence(snapshot()) && sequence().syncGroups.isEmpty() && c.redoEditSequence(snapshot()) && sequence().syncGroups == saved.syncGroups, c.errorMessage());
    auto stale = snapshot(); const auto unlink = request("unlink", saved.syncGroups[0].id);
    preview = c.previewEditSequenceSynchronization(stale, unlink);
    require(c.closeProject() && c.openProject(path) && sequence().syncGroups == saved.syncGroups, c.errorMessage());
    require(!c.applyEditSequenceSynchronization(stale, unlink, preview["confirmation"].toString()), "reopened stale request accepted");
    ProjectInfo info; ProjectDraft draft; require(c.captureEditSequence(snapshot(), &info, &draft, &error), error);
    require(c.duplicateEpisode(c.currentEpisodeId()), c.errorMessage()); QElapsedTimer timer; timer.start();
    while (c.saveStatus() != "saved" && c.saveStatus() != "failed" && timer.elapsed() < 10000) QCoreApplication::processEvents();
    require(c.saveStatus() == "saved", c.errorMessage());
    auto duplicated = c.editSequences()[0].toMap()["syncGroups"].toList()[0].toMap();
    require(duplicated["id"].toString() != saved.syncGroups[0].id && duplicated["referenceId"].toString() != saved.syncGroups[0].referenceId, "episode sync identity reused");
    const auto copiedBaseline = c.editSequenceSnapshot(c.editSequences()[0].toMap()["versionId"].toString());
    const auto copiedReport = c.editSequenceSynchronization(copiedBaseline);
    require(copiedReport["ready"].toBool(), copiedReport["error"].toString());
    for (const auto& member : copiedReport["groups"].toList()[0].toMap()["members"].toList())
        require(member.toMap()["status"] == "aligned", "episode copy introduced drift");
    require(c.closeProject(), c.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, root.filePath("sync.sfpackage"), {}, &error)
        && ProjectPackageService::restorePackage(root.filePath("sync.sfpackage"), root.path(), &restored, &error), error);
    require(c.openProject(restored.path) && c.selectEpisode(saved.episodeId) && sequence().syncGroups == saved.syncGroups, c.errorMessage());
    require(c.closeProject(), c.errorMessage());
    database(restored.path + "/project.sqlite", [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=49"); });
    require(!c.openProject(restored.path), "old schema accepted synchronization future fields");
    database(restored.path + "/project.sqlite", [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "49", "failed migration changed version"); });
    std::cout << "PASS migration/backup/old-byte preservation, preview confirmation, transaction rollback, history, reopen, episode and package\n";
}
}
int main(int argc, char** argv) {
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { exactAndFailure(); roundingAndRebase(); linkageAndCopies(); transactionsAndMigration(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
