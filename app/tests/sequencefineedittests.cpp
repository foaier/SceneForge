#include "../src/project/sequencefineedit.h"
#include "../src/project/sequencehandles.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequenceassembly.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QDir>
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
QByteArray bytes(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), path); return f.readAll(); }
EditSequenceDraft model()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "精剪"; s.language = "中文"; s.frameRate = {25, 1};
    SequenceVideoTrack video{id(), "画面", true, {}}; SequenceAudioTrack audio{id(), "声音", false, {}};
    SequenceGraphicTrack graphics{id(), "图形", true, {}};
    for (int i = 0; i < 3; ++i) {
        SequenceVideoClip v; v.id = id(); v.source = {id(), QString(64, 'a'), id(), 0}; v.sourceRate = {25, 1};
        v.sourceFrameCount = 1000; v.sourceIn = 100 + i * 100; v.sourceOut = v.sourceIn + 20; v.startFrame = i * 20;
        video.clips.append(v);
        SequenceAudioClip a; a.id = id(); a.source = {id(), QString(64, 'b'), id(), 0}; a.sourceSampleRate = 44100;
        a.sourceSampleCount = 160000; a.sourceIn = 10000 + i * 30000; a.sourceOut = a.sourceIn + 22050; a.startSample = i * 24000;
        audio.clips.append(a);
        SequenceGraphicClip g; g.id = id(); g.name = "图形"; g.kind = "rectangle";
        g.start = media::frameBoundary(i * 20, s.frameRate); g.end = media::frameBoundary((i + 1) * 20, s.frameRate); graphics.clips.append(g);
    }
    s.videoTracks = {video}; s.audioTracks = {audio}; s.graphicTracks = {graphics};
    s.subtitleBindings = {{id(), id(), id(), QString(64, 'c'), 0, 5000, 0}};
    s.groups = {{id(), id(), "中间镜头", "custom", {}, {video.clips[1].id, audio.clips[1].id, graphics.clips[1].id}}};
    s.annotations = {{id(), "marker", "固定标记", {}, {1, 1}, false}};
    QString error; require(validateEditSequence(s, &error), error); return s;
}
SequenceFineEditRequest request(const EditSequenceDraft& s, const QString& operation, qint64 delta = 5, QString edge = "out")
{ return {operation, s.videoTracks[0].clips[1].id, edge, delta, {}}; }
EditSequenceDraft apply(const EditSequenceDraft& s, const SequenceFineEditRequest& r)
{ SequenceFineEditPlan result; QString error; require(planSequenceFineEdit(s, r, &result, &error), error); return result.sequence; }
QPair<QString, qint64> picture(const EditSequenceDraft& s, qint64 frame)
{
    for (const auto& c : s.videoTracks[0].clips) if (frame >= c.startFrame && frame < c.startFrame + sequenceVideoFrameCount(c, s.frameRate))
        return {c.source.assetId, sequenceVideoSourcePosition(c, s.frameRate, frame - c.startFrame)};
    return {};
}
void editingSemantics()
{
    const auto s = model(); auto r = request(s, "roll"); auto result = apply(s, r);
    for (qint64 f = 0; f < 60; ++f) {
        const auto expected = f >= 40 && f < 45 ? QPair<QString,qint64>{s.videoTracks[0].clips[1].source.assetId, 200 + f - 20} : picture(s, f);
        require(picture(result, f) == expected, "roll altered unselected content or did not extend actual source");
    }
    require(result.videoTracks[0].clips[1].window->sourceHandles && result.annotations == s.annotations, "source handles absent or marker moved");
    r = request(s, "slide", 5, {}); result = apply(s, r);
    for (qint64 f = 0; f < 60; ++f) {
        const int selected = f < 25 ? 0 : f < 45 ? 1 : 2;
        const qint64 native = selected == 0 ? 100 + f : selected == 1 ? 200 + f - 25 : 300 + f - 40;
        require(picture(result, f) == QPair<QString,qint64>{s.videoTracks[0].clips[selected].source.assetId, native}, "slide source or outer duration wrong");
    }
    r = request(s, "slip", 50, {}); result = apply(s, r);
    for (qint64 f = 20; f < 40; ++f) require(picture(result, f).second == 250 + f - 20, "slip did not reach raw source beyond trim");
    require(result.videoTracks[0].clips[1].startFrame == 20 && sequenceVideoFrameCount(result.videoTracks[0].clips[1], result.frameRate) == 20,
        "slip changed placement or duration");
    r = request(s, "ripple-trim"); r.rippleIds = {s.graphicTracks[0].id, s.subtitleBindings[0].id}; result = apply(s, r);
    require(sequenceVideoFrameCount(result.videoTracks[0].clips[1], result.frameRate) == 25 && result.videoTracks[0].clips[2].startFrame == 45
        && media::frameAtBoundary(result.graphicTracks[0].clips[2].start, result.frameRate) == 45
        && result.audioTracks == s.audioTracks && result.subtitleBindings.size() == 2, "ripple out scope mismatch");
    r = request(s, "ripple-trim", 5, "in"); result = apply(s, r);
    require(result.videoTracks[0].clips[1].startFrame == 20 && result.videoTracks[0].clips[2].startFrame == 35
        && picture(result, 20).second == 205, "ripple in failed to pin placement and remove original head");
    r = request(s, "ripple-trim", -5, "in"); result = apply(s, r);
    require(picture(result, 20).second == 195 && result.videoTracks[0].clips[2].startFrame == 45, "ripple in failed source handle extension");
    r = request(s, "trim", -5); result = apply(s, r);
    require(picture(result, 35).first.isEmpty() && result.videoTracks[0].clips[2] == s.videoTracks[0].clips[2], "normal trim moved neighbor");
    r = request(s, "ripple-delete", 0, {}); r.rippleIds = {s.audioTracks[0].id, s.subtitleBindings[0].id}; result = apply(s, r);
    require(result.videoTracks[0].clips.size() == 2 && result.videoTracks[0].clips[1].startFrame == 20
        && result.graphicTracks == s.graphicTracks && !result.groups[0].memberIds.contains(r.clipId), "ripple delete left group member or moved unselected graphic");
    r = request(s, "delete", 0, {}); result = apply(s, r);
    require(result.videoTracks[0].clips[1].startFrame == 40 && result.audioTracks == s.audioTracks, "ordinary delete collapsed timeline");
    std::cout << "PASS trim/ripple head-tail/roll/slip/slide/delete, actual source handles, selected scopes, groups and fixed markers\n";
}
void audioGraphicsAndFailures()
{
    const auto s = model(); auto r = request(s, "slip", -1001, {}); r.clipId = s.audioTracks[0].clips[1].id;
    auto result = apply(s, r); const auto& a = result.audioTracks[0].clips[1];
    require(a.window->first == -1001 && a.window->last == 22999 && a.window->sourceHandles && a.startSample == 24000, "audio slip lost signed phase anchor");
    r.operation = "roll"; r.edge = "out"; r.delta = 2003; result = apply(s, r);
    require(sequenceAudioSampleCount(result.audioTracks[0].clips[1]) == 26003 && result.audioTracks[0].clips[2].startSample == 50003, "sample-accurate audio roll rounded to frames");
    r = request(s, "slide", 5, {}); r.clipId = s.graphicTracks[0].clips[1].id; result = apply(s, r);
    require(media::frameAtBoundary(result.graphicTracks[0].clips[1].start, result.frameRate) == 25, "static content slide rejected");
    SequenceFineEditPlan unchanged; unchanged.sequence = result; QString error;
    const auto reject = [&](const EditSequenceDraft& source, const SequenceFineEditRequest& input,
                            std::source_location at = std::source_location::current()) {
        require(!planSequenceFineEdit(source, input, &unchanged, &error) && unchanged.sequence == result && !error.isEmpty(), "invalid edit changed output", at);
    };
    r.operation = "slip"; reject(s, r);
    r = request(s, "trim"); reject(s, r); // 普通延长撞到后段。
    r = request(s, "roll", 20); reject(s, r); // 吃掉整个相邻片段。
    r = request(s, "slip", -201, {}); reject(s, r);
    auto gap = s; gap.videoTracks[0].clips[2].startFrame += 1; r = request(s, "roll"); reject(gap, r);
    auto locked = s; locked.lockedIds = {s.videoTracks[0].clips[2].id}; reject(locked, r);
    r = request(s, "ripple-trim"); r.rippleIds = {s.audioTracks[0].id}; locked = s; locked.lockedIds = {s.audioTracks[0].id};
    require(apply(locked, r).audioTracks == locked.audioTracks, "unaffected locked track incorrectly blocked ripple beyond its end");
    r.edge = "in"; reject(locked, r);
    r.rippleIds = {s.videoTracks[0].id}; reject(s, r); r.rippleIds = {id()}; reject(s, r);
    r = request(s, "ripple-trim", -21, "out"); reject(s, r);
    r = request(s, "slide", 1, "out"); reject(s, r);
    std::cout << "PASS sample-accurate audio, static graphics, missing handles/neighbors, locks, overlap and atomic rejections\n";
}
void codecAndReuse()
{
    auto s = model(); s = apply(s, request(s, "slip", -5, {}));
    auto r = request(s, "slip", -1001, {}); r.clipId = s.audioTracks[0].clips[1].id; s = apply(s, r);
    QByteArray encoded; QString error; EditSequenceDraft decoded;
    require(encodeEditSequence(s, &encoded, &error) && decodeEditSequence(encoded, &decoded, &error) && decoded == s, error);
    auto object = QJsonDocument::fromJson(encoded).object(); require(object["formatVersion"] == 13, "handles not versioned");
    auto invalid = object; invalid["formatVersion"] = 12;
    require(!decodeEditSequence(QJsonDocument(invalid).toJson(), &decoded, &error) && decoded == s, "legacy accepted future field");
    auto audio = object["audioTracks"].toArray(); auto track = audio[0].toObject(); auto clips = track["clips"].toArray(); auto clip = clips[1].toObject();
    auto window = clip["window"].toObject(); window["first"] = "-01"; clip["window"] = window; clips[1] = clip; track["clips"] = clips; audio[0] = track; invalid = object; invalid["audioTracks"] = audio;
    require(!decodeEditSequence(QJsonDocument(invalid).toJson(), &decoded, &error) && decoded == s, "noncanonical signed window accepted");
    SequenceCutPlan cut;
    require(planSequenceCut(s, {"split", s.audioTracks[0].clips[1].id, {}, 25001}, &cut, &error), error);
    require(cut.sequence.audioTracks[0].clips[1].window->sourceHandles && cut.sequence.audioTracks[0].clips[2].window->sourceHandles, "split lost handles");
    SequenceAssemblyPlan copied;
    require(planSequenceAssembly(s, {"copy", s.audioTracks[0].clips[1].id, s.audioTracks[0].id, {}, 0, 100, 100000, false, {}}, &copied, &error)
        && copied.sequence.audioTracks[0].clips.last().window->sourceHandles, "copy lost handles: " + error);
    for (int i = 0; i < 5; ++i) for (const auto rate : {media::FrameRate{24000,1001}, {30000,1001}, {25,1}}) {
        EditSequenceDraft converted; QStringList notices;
        require(planSequenceFormat(decoded, {1920,1080,2,rate}, &converted, &notices, &error), error); decoded = converted;
    }
    require(picture(decoded, 20) == picture(s, 20) && decoded.audioTracks == s.audioTracks, "format roundtrip drifted handles");
    std::cout << "PASS format 13 signed windows, strict legacy rejection, split/copy preservation and rate roundtrip\n";
}
QVariantMap values(const SequenceFineEditRequest& r)
{ return {{"clipId", r.clipId}, {"delta", QString::number(r.delta)}, {"edge", r.edge}, {"mode", "frames"}, {"operation", r.operation}, {"rippleIds", r.rippleIds}}; }
struct Fixture {
    QTemporaryDir root; ProjectController c; QString path, version;
    Fixture() {
        ProjectRepository repo; ProjectInfo info; ProjectDraft draft; QString error;
        require(repo.setLibraryRoot(root.path(), &error) && repo.createProject("精剪", {}, "series", &info, &error) && repo.loadDraft(&draft, &error), error);
        auto s = model(); s.episodeId = draft.episodes[0].id; draft.editSequences = {s}; require(repo.saveDraft(draft, &error), error);
        path = info.path; version = s.versionId; repo.closeProject(); require(c.setLibraryRoot(root.path()) && c.openProject(path), c.errorMessage());
    }
    QVariantMap baseline() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() { EditSequenceDraft s; QString error; require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline()["sequence"].toMap())).toJson(), &s, &error), error); return s; }
};
void transactionsAndMigration()
{
    Fixture f; auto& c = f.c; auto baseline = f.baseline(); const auto original = f.sequence(); const auto history = c.editSequenceHistory(baseline);
    auto input = values(request(original, "roll")); input["mode"] = "ndf"; input["delta"] = "00:00:00:05";
    auto preview = c.previewEditSequenceFineEdit(baseline, input); require(preview["ready"].toBool() && preview["canApply"].toBool(), preview["error"].toString());
    require(f.sequence() == original && !c.applyEditSequenceFineEdit(baseline, input, {}), "preview wrote without consent");
    auto changed = input; changed["delta"] = "00:00:00:06"; require(!c.applyEditSequenceFineEdit(baseline, changed, preview["confirmation"].toString()), "stale parameter applied");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.path + "/project.sqlite", [&](auto& db) { sql(db, QString("CREATE TRIGGER trim_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applyEditSequenceFineEdit(baseline, input, preview["confirmation"].toString()) && f.sequence() == original && c.editSequenceHistory(baseline) == history, "failed trim consumed history");
        database(f.path + "/project.sqlite", [](auto& db) { sql(db, "DROP TRIGGER trim_failure"); });
    }
    require(c.applyEditSequenceFineEdit(baseline, input, preview["confirmation"].toString()), c.errorMessage()); const auto saved = f.sequence();
    require(c.undoEditSequence(f.baseline()) && f.sequence().videoTracks == original.videoTracks && c.redoEditSequence(f.baseline()) && f.sequence().videoTracks == saved.videoTracks, c.errorMessage());
    const auto copy = c.copyEditSequence(f.baseline(), "独立版"); const auto independent = c.editSequenceSnapshot(copy)["sequence"];
    input = values(request(saved, "slip", 10, {})); baseline = f.baseline(); preview = c.previewEditSequenceFineEdit(baseline, input);
    require(c.applyEditSequenceFineEdit(baseline, input, preview["confirmation"].toString()) && c.editSequenceSnapshot(copy)["sequence"] == independent, c.errorMessage());
    const auto after = f.sequence(); baseline = f.baseline(); preview = c.previewEditSequenceFineEdit(baseline, input);
    require(c.closeProject() && c.openProject(f.path) && f.sequence() == after && !c.applyEditSequenceFineEdit(baseline, input, preview["confirmation"].toString()), "reopen lost handles or reused session");
    ProjectInfo info, restored; ProjectDraft draft; QString error; require(c.captureEditSequence(f.baseline(), &info, &draft, &error) && c.closeProject(), error);
    const auto package = f.root.filePath("fine-edit.sfpackage");
    require(ProjectPackageService::createPackage(info, package, {}, &error) && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && c.openProject(restored.path) && f.sequence() == after && c.undoEditSequence(f.baseline()) && c.redoEditSequence(f.baseline()), error + c.errorMessage());
    Fixture old; require(old.c.closeProject(), old.c.errorMessage()); const auto dbPath = old.path + "/project.sqlite"; QString json, oldHistory;
    database(dbPath, [&](auto& db) { json = scalar(db, "SELECT data_json FROM edit_sequence_versions"); oldHistory = scalar(db, "SELECT data_json FROM edit_sequence_history"); sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=48"); });
    require(old.c.openProject(old.path) && old.c.closeProject(), old.c.errorMessage());
    database(dbPath, [&](auto& db) { require(scalar(db, "PRAGMA user_version") == "64" && scalar(db, "SELECT data_json FROM edit_sequence_versions") == json
        && scalar(db, "SELECT data_json FROM edit_sequence_history") == oldHistory, "migration changed legacy bytes"); });
    require(QDir(old.path + "/backups/migrations").entryList({"before-schema-49-*.sqlite"}, QDir::Files).size() == 1, "migration backup missing");
    require(c.closeProject(), c.errorMessage());
    database(restored.path + "/project.sqlite", [](auto& db) { sql(db, QStringLiteral("DROP TABLE IF EXISTS sequence_review_runs")); sql(db, "PRAGMA user_version=48"); });
    const auto before = bytes(restored.path + "/project.sqlite");
    require(!c.openProject(restored.path) && bytes(restored.path + "/project.sqlite") == before, "future handles upgraded old database");
    std::cout << "PASS timecode confirmation, two failures, undo/redo, independent version, reopen/package and byte-preserving migration\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { editingSemantics(); audioGraphicsAndFailures(); codecAndReuse(); transactionsAndMigration(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
