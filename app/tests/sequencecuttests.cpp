#include "../src/project/sequencecut.h"
#include "../src/project/sequencemove.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/projectcontroller.h"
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
void database(const QString& path, const std::function<void(QSqlDatabase&)>& action) {
    const auto name = id();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path); require(db.open(), db.lastError().text()); action(db); db.close(); }
    QSqlDatabase::removeDatabase(name);
}
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
QString scalar(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text) && q.next(), q.lastError().text()); return q.value(0).toString(); }
QByteArray bytes(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
EditSequenceDraft model()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "混合素材拆分"; s.language = "中文"; s.frameRate = {60000, 1001};
    SequenceVideoClip video; video.id = id(); video.source = {id(), QString(64, 'a'), id(), 0}; video.sourceRate = {24000, 1001};
    video.sourceFrameCount = 1000; video.sourceIn = 13; video.sourceOut = 113; video.startFrame = 7;
    s.videoTracks = {{id(), "画面", true, {video}}};
    SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 1}; audio.sourceSampleRate = 44100;
    audio.sourceSampleCount = 88200; audio.sourceIn = 13; audio.sourceOut = 44130; audio.startSample = 123;
    s.audioTracks = {{id(), "声音", false, {audio}}};
    SequenceGraphicClip graphic; graphic.id = id(); graphic.name = "片头"; graphic.kind = "rectangle"; graphic.start = {1, 3}; graphic.end = {8, 3};
    s.graphicTracks = {{id(), "图形", true, {graphic}}};
    s.groups = {{id(), id(), "组合", "custom", {}, {video.id, audio.id, graphic.id}}};
    QString error; require(validateEditSequence(s, &error), error); return s;
}
SequenceCutPlan cut(const EditSequenceDraft& s, const QString& operation, const QString& first, qint64 position = 0, const QString& second = {})
{ SequenceCutPlan result; QString error; require(planSequenceCut(s, {operation, first, second, position}, &result, &error), error); return result; }
void equalVideo(const EditSequenceDraft& original, const EditSequenceDraft& divided)
{
    const auto& source = original.videoTracks[0].clips[0]; qint64 counted = 0;
    for (const auto& clip : divided.videoTracks[0].clips) {
        require(clip.source == source.source && clip.sourceIn == source.sourceIn && clip.sourceOut == source.sourceOut, "split changed native source range");
        for (qint64 frame = 0; frame < sequenceVideoFrameCount(clip, divided.frameRate); ++frame) {
            const auto originalFrame = clip.startFrame + frame - source.startFrame;
            const auto expected = std::min<qint64>(source.sourceOut - 1, source.sourceIn + media::mapFramePosition(originalFrame,
                original.frameRate, source.sourceRate, media::FrameRounding::Down));
            require(sequenceVideoSourcePosition(clip, divided.frameRate, frame) == expected, "split restarted source sampling phase"); ++counted;
        }
    }
    require(counted == sequenceVideoFrameCount(source, original.frameRate), "split lost or repeated timeline frames");
}
void exactWindowsAndFormats()
{
    auto original = model(); const auto videoId = original.videoTracks[0].clips[0].id;
    auto plan = cut(original, "split", videoId, 8); equalVideo(original, plan.sequence);
    plan = cut(original, "split", videoId, 38);
    const auto right = plan.sequence.videoTracks[0].clips[1].id;
    require(plan.sequence.groups[0].memberIds.contains(right) && plan.sequence.groups[0].memberIds.size() == 4, "split lost group membership");
    plan = cut(plan.sequence, "split", right, 78); equalVideo(original, plan.sequence);
    QString error; QStringList notices; auto divided = plan.sequence; auto reference = original;
    for (int cycle = 0; cycle < 12; ++cycle) for (const media::FrameRate rate : {media::FrameRate{24000, 1001}, {25, 1}, {30000, 1001}, {60000, 1001}}) {
        EditSequenceDraft a, b;
        require(planSequenceFormat(reference, {1920, 1080, 2, rate}, &a, &notices, &error)
            && planSequenceFormat(divided, {1920, 1080, 2, rate}, &b, &notices, &error), error);
        reference = a; divided = b; equalVideo(reference, divided);
    }
    require(divided.videoTracks == plan.sequence.videoTracks, "repeated rate conversion drifted split anchors");
    // 右段移至零点后，原取样起点为负，但内容必须与移动前完全相同。
    SequenceMovePlan moved; const auto& oldRight = divided.videoTracks[0].clips[2];
    auto isolated = divided; isolated.videoTracks[0].clips = {oldRight}; isolated.groups.clear();
    require(planSequenceMove(isolated, {oldRight.id}, -oldRight.startFrame, &moved, &error), error);
    require(moved.sequence.videoTracks[0].clips[0].window->origin.start.numerator < 0, "sampling origin was silently clamped");
    for (qint64 i = 0; i < sequenceVideoFrameCount(oldRight, divided.frameRate); ++i)
        require(sequenceVideoSourcePosition(oldRight, divided.frameRate, i)
            == sequenceVideoSourcePosition(moved.sequence.videoTracks[0].clips[0], divided.frameRate, i), "move changed source phase");
    const auto firstPair = cut(original, "split", videoId, 38);
    auto joined = cut(firstPair.sequence, "merge", videoId, 0, firstPair.sequence.videoTracks[0].clips[1].id);
    equalVideo(original, joined.sequence); require(joined.sequence.groups == original.groups, "merge did not restore group member identity");
    const auto audioId = original.audioTracks[0].clips[0].id; const auto audioCount = sequenceAudioSampleCount(original.audioTracks[0].clips[0]);
    auto sound = cut(original, "split", audioId, 1124); const auto second = sound.sequence.audioTracks[0].clips[1];
    require(sound.sequence.audioTracks[0].clips[0].window->last == 1001 && second.window->first == 1001
        && second.startSample == 1124 && sequenceAudioSampleCount(sound.sequence.audioTracks[0].clips[0]) + sequenceAudioSampleCount(second) == audioCount, "audio split quantized or restarted output window");
    joined = cut(sound.sequence, "merge", audioId, 0, second.id);
    require(sequenceAudioSampleCount(joined.sequence.audioTracks[0].clips[0]) == audioCount, "audio merge lost samples");
    const auto graphicId = original.graphicTracks[0].clips[0].id;
    auto picture = cut(original, "split", graphicId, 80); const auto graphicSecond = picture.sequence.graphicTracks[0].clips[1].id;
    joined = cut(picture.sequence, "merge", graphicId, 0, graphicSecond);
    require(joined.sequence.graphicTracks == original.graphicTracks, "graphic merge lost exact boundaries/style");
    std::cout << "PASS mixed-rate phase, repeated cuts/conversions, negative origin movement, sample windows, groups and lossless joins\n";
}
void codecsAndRejections()
{
    const auto original = model(); QString error;
    const auto videoId = original.videoTracks[0].clips[0].id;
    auto divided = cut(original, "split", videoId, 38).sequence;
    divided = cut(divided, "split", divided.audioTracks[0].clips[0].id, 1124).sequence;
    QByteArray encoded; EditSequenceDraft decoded;
    require(encodeEditSequence(divided, &encoded, &error) && decodeEditSequence(encoded, &decoded, &error) && decoded == divided, error);
    const auto object = QJsonDocument::fromJson(encoded).object(); require(object["formatVersion"] == 12, "window format not versioned");
    const auto reject = [&](const QJsonObject& bad) { decoded = divided; require(!decodeEditSequence(QJsonDocument(bad).toJson(), &decoded, &error) && decoded == divided, "invalid window JSON accepted"); };
    auto bad = object; bad["formatVersion"] = 11; reject(bad);
    for (const auto& field : {"window", "timelineFrames"}) {
        bad = object; auto tracks = bad["videoTracks"].toArray(); auto track = tracks[0].toObject(); auto clips = track["clips"].toArray(); auto clip = clips[0].toObject();
        if (QString(field) == "window") clip.remove(field); else clip[field] = 99999999;
        clips[0] = clip; track["clips"] = clips; tracks[0] = track; bad["videoTracks"] = tracks; reject(bad);
    }
    auto invalid = divided; invalid.audioTracks[0].clips[0].window->first = -1; require(!validateEditSequence(invalid, &error), "negative audio window accepted");
    invalid = divided; invalid.videoTracks[0].clips[0].window->origin.durationFrames = 1; require(!validateEditSequence(invalid, &error), "fake sampling origin accepted");
    SequenceCutPlan result; result.sequence = original;
    for (qint64 position : {qint64(0), qint64(7), qint64(257), qint64(9999999999LL)})
        require(!planSequenceCut(original, {"split", videoId, {}, position}, &result, &error) && result.sequence == original, "invalid cut changed output");
    auto locked = original; locked.lockedIds = {locked.videoTracks[0].id};
    require(!planSequenceCut(locked, {"split", videoId, {}, 38}, &result, &error), "track lock bypassed by split");
    auto a = divided.videoTracks[0].clips[0], b = divided.videoTracks[0].clips[1];
    divided.lockedIds = {b.id}; require(!planSequenceCut(divided, {"merge", a.id, b.id, 0}, &result, &error), "locked second fragment merged away");
    divided.lockedIds.clear(); divided.videoTracks[0].clips[1].source.assetId = id();
    require(!planSequenceCut(divided, {"merge", a.id, b.id, 0}, &result, &error), "different source silently merged");
    divided.videoTracks[0].clips[1].startFrame += 100;
    auto& w = *divided.videoTracks[0].clips[1].window;
    w.origin.start = media::shiftFrameBoundary(w.origin.start, 100, divided.frameRate);
    w.first = media::shiftFrameBoundary(w.first, 100, divided.frameRate); w.last = media::shiftFrameBoundary(w.last, 100, divided.frameRate);
    require(planSequenceCut(divided, {"append", a.id, b.id, 0}, &result, &error), error);
    require(result.sequence.videoTracks[0].clips[1].startFrame == 38 && result.sequence.videoTracks[0].clips[1].source.assetId != a.source.assetId, "concat lost independent media");
    std::cout << "PASS strict versioned windows, bounds/locks/foreign-source rejection and independent concatenation\n";
}
struct Fixture {
    QTemporaryDir root; ProjectController c; QString path, version, dbPath;
    Fixture() {
        ProjectRepository repo; ProjectInfo info; ProjectDraft draft; QString error;
        require(repo.setLibraryRoot(root.path(), &error) && repo.createProject("切点事务", {}, "series", &info, &error) && repo.loadDraft(&draft, &error), error);
        auto s = model(); s.episodeId = draft.episodes[0].id; draft.editSequences = {s};
        // 结构夹具不宣称虚构来源可播放；实际音画另由媒体引擎专项验证。
        require(repo.saveDraft(draft, &error), error); repo.closeProject(); path = info.path; dbPath = path + "/project.sqlite"; version = s.versionId;
        require(c.setLibraryRoot(root.path()) && c.openProject(path), c.errorMessage());
    }
    QVariantMap baseline() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() { EditSequenceDraft s; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline()["sequence"].toMap())).toJson(), &s, &error), error); return s; }
};
QVariantMap request(const QString& id, const QString& position)
{ return {{"operation", "split"}, {"firstId", id}, {"secondId", ""}, {"position", position}}; }
void transactionsAndPersistence()
{
    Fixture f; auto& c = f.c; auto original = f.sequence(); const auto firstId = original.videoTracks[0].clips[0].id;
    auto values = request(firstId, "38"); auto baseline = f.baseline(); const auto history = c.editSequenceHistory(baseline);
    auto preview = c.previewEditSequenceCut(baseline, values); require(preview["ready"].toBool() && preview["canApply"].toBool(), preview["error"].toString());
    require(f.sequence() == original && c.editSequenceHistory(baseline) == history && !c.applyEditSequenceCut(baseline, values, {}), "unconfirmed preview wrote content");
    auto changed = values; changed["position"] = "39";
    require(!c.applyEditSequenceCut(baseline, changed, preview["confirmation"].toString()), "changed cut used old preview");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.dbPath, [&](auto& db) { sql(db, QString("CREATE TRIGGER cut_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applyEditSequenceCut(baseline, values, preview["confirmation"].toString()) && f.sequence() == original && c.editSequenceHistory(baseline) == history, "failed cut consumed state/history");
        database(f.dbPath, [](auto& db) { sql(db, "DROP TRIGGER cut_failure"); });
    }
    require(c.applyEditSequenceCut(baseline, values, preview["confirmation"].toString()), c.errorMessage());
    const auto divided = f.sequence(); equalVideo(original, divided);
    require(!c.applyEditSequenceCut(baseline, values, preview["confirmation"].toString()), "old revision applied twice");
    require(c.undoEditSequence(f.baseline()) && f.sequence().videoTracks == original.videoTracks && c.redoEditSequence(f.baseline())
        && f.sequence().videoTracks == divided.videoTracks, "cut undo/redo lost windows");
    const auto clip = f.sequence().videoTracks[0].clips[1];
    require(!c.changeEditSequenceClip(f.baseline(), clip.id, {{"sourceIn", 14}}), "native trim silently destroyed split window");
    require(c.changeEditSequenceClip(f.baseline(), clip.id, {{"start", clip.startFrame + 100}}) && f.sequence().videoTracks[0].clips[1].window, c.errorMessage());
    require(c.changeEditSequenceClip(f.baseline(), clip.id, {{"sourceIn", 14}, {"resetWindow", true}})
        && !f.sequence().videoTracks[0].clips[1].window, "explicit source replacement failed");
    require(c.undoEditSequence(f.baseline()) && c.undoEditSequence(f.baseline()), c.errorMessage());
    const auto copy = c.copyEditSequence(f.baseline(), "独立剪辑"); require(!copy.isEmpty(), c.errorMessage());
    const auto copyBefore = c.editSequenceSnapshot(copy)["sequence"];
    values = request(f.sequence().audioTracks[0].clips[0].id, "1124"); preview = c.previewEditSequenceCut(f.baseline(), values);
    require(c.applyEditSequenceCut(f.baseline(), values, preview["confirmation"].toString()) && c.editSequenceSnapshot(copy)["sequence"] == copyBefore, c.errorMessage());
    auto saved = f.sequence(); baseline = f.baseline(); preview = c.previewEditSequenceCut(baseline, request(firstId, "20"));
    require(c.closeProject() && c.openProject(f.path) && f.sequence() == saved, c.errorMessage());
    require(!c.applyEditSequenceCut(baseline, request(firstId, "20"), preview["confirmation"].toString()), "reopened session reused confirmation");
    ProjectInfo info; ProjectDraft draft; QString error;
    require(c.captureEditSequence(f.baseline(), &info, &draft, &error) && c.closeProject(), error);
    ProjectInfo restored; const auto package = f.root.filePath("cut.sfpackage");
    require(ProjectPackageService::createPackage(info, package, {}, &error) && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && c.openProject(restored.path) && f.sequence() == saved, error + c.errorMessage());
    require(c.undoEditSequence(f.baseline()) && c.redoEditSequence(f.baseline()) && f.sequence().audioTracks == saved.audioTracks, c.errorMessage());
    std::cout << "PASS preview binding, two failure points, undo/redo, protected source reset, independent copy, stale session, reopen/package\n";
}
void migration()
{
    Fixture legacy; require(legacy.c.closeProject(), legacy.c.errorMessage()); QString content, history;
    database(legacy.dbPath, [&](auto& db) { content = scalar(db, "SELECT data_json FROM edit_sequence_versions"); history = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=47"); });
    require(legacy.c.openProject(legacy.path) && legacy.c.closeProject(), legacy.c.errorMessage());
    database(legacy.dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == content
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == history, "window migration rewrote old data"); });
    require(QDir(legacy.path + "/backups/migrations").entryList({"before-schema-48-*.sqlite"}, QDir::Files).size() == 1, "window migration backup missing");
    Fixture future; const auto original = future.sequence(); const auto values = request(original.videoTracks[0].clips[0].id, "38");
    auto preview = future.c.previewEditSequenceCut(future.baseline(), values);
    require(future.c.applyEditSequenceCut(future.baseline(), values, preview["confirmation"].toString()), future.c.errorMessage());
    const auto windowed = future.sequence(); QByteArray encoded; QString error; require(encodeEditSequence(windowed, &encoded, &error), error);
    require(future.c.closeProject(), future.c.errorMessage()); database(future.dbPath, [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=47"); });
    const auto before = bytes(future.dbPath); require(!future.c.openProject(future.path) && bytes(future.dbPath) == before, "future window migrated in old database");
    for (bool disguised : {false, true}) {
        auto json = QJsonDocument::fromJson(encoded).object(); if (disguised) json["formatVersion"] = 11;
        database(legacy.dbPath, [&](auto& db) {
            QSqlQuery q(db); q.prepare("UPDATE content_history SET snapshot_json=json_set(snapshot_json,'$.editSequences',json(?)) WHERE scope_type='project'");
            q.addBindValue(QString::fromUtf8(QJsonDocument(QJsonArray{json}).toJson(QJsonDocument::Compact)));
            require(q.exec() && q.numRowsAffected() > 0, "history-only fixture missing"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=47");
        });
        const auto bytesBefore = bytes(legacy.dbPath);
        require(!legacy.c.openProject(legacy.path) && bytes(legacy.dbPath) == bytesBefore, "future/disguised window in project history accepted");
    }
    std::cout << "PASS byte-preserving schema migration, backups, future current/history and disguised future-field rejection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { exactWindowsAndFormats(); codecsAndRejections(); transactionsAndPersistence(); migration(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
