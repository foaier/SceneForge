#include "../src/project/sequenceassembly.h"
#include "../src/project/sequencecliprange.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequenceformat.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/projectpackageservice.h"
#include <QCoreApplication>
#include <QElapsedTimer>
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
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery query(db); require(query.exec(text), query.lastError().text()); }
EditSequenceDraft model()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "组装范围"; s.language = "中文"; s.frameRate = {60000, 1001};
    SequenceVideoClip video; video.id = id(); video.source = {id(), QString(64, 'a'), id(), 0}; video.sourceRate = {24000, 1001};
    video.sourceFrameCount = 1000; video.sourceIn = 7; video.sourceOut = 47;
    auto donor = video; donor.id = id(); donor.source.assetId = id(); donor.sourceIn = 13; donor.sourceOut = 63; donor.startFrame = 200;
    s.videoTracks = {{id(), "目标", true, {video}}, {id(), "来源", true, {donor}}};
    SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 1}; audio.sourceSampleRate = 44100;
    audio.sourceSampleCount = 200000; audio.sourceIn = 13; audio.sourceOut = 88213; audio.startSample = 3;
    s.audioTracks = {{id(), "声音", false, {audio}}};
    SequenceGraphicClip graphic; graphic.id = id(); graphic.name = "形状"; graphic.kind = "rectangle"; graphic.start = {0, 1}; graphic.end = {2, 1};
    s.graphicTracks = {{id(), "图形", true, {graphic}}};
    s.subtitleBindings = {{id(), id(), id(), QString(64, 'c'), 0, 2500, 0}};
    s.annotations = {{id(), "marker", "绝对标记", {}, {1, 1}, false}};
    s.groups = {{id(), id(), "原内容", "custom", {}, {video.id, audio.id, graphic.id, s.subtitleBindings[0].id}}};
    QString error; require(validateEditSequence(s, &error), error); return s;
}
SequenceAssemblyRequest request(const EditSequenceDraft& s, const QString& operation)
{ return {operation, s.videoTracks[1].clips[0].id, s.videoTracks[0].id, {}, 3, 12, 30, false, {}}; }
SequenceAssemblyPlan apply(const EditSequenceDraft& source, const SequenceAssemblyRequest& request)
{ SequenceAssemblyPlan result; QString error; require(planSequenceAssembly(source, request, &result, &error), error); return result; }
QPair<QString, qint64> at(const EditSequenceDraft& s, qint64 frame)
{
    for (const auto& clip : s.videoTracks[0].clips) if (frame >= clip.startFrame && frame < clip.startFrame + sequenceVideoFrameCount(clip, s.frameRate))
        return {clip.source.assetId, sequenceVideoSourcePosition(clip, s.frameRate, frame - clip.startFrame)};
    return {};
}
void insertionAndOverwrite()
{
    const auto source = model(); auto values = request(source, "insert");
    values.rippleIds = {source.audioTracks[0].id, source.graphicTracks[0].id, source.subtitleBindings[0].id};
    const auto result = apply(source, values); const auto& sequence = result.sequence;
    require(sequence.videoTracks[0].clips.size() == 3 && sequence.videoTracks[1] == source.videoTracks[1], "insert changed donor or missed split");
    const auto donor = source.videoTracks[1].clips[0];
    for (qint64 frame = 0; frame < 112; ++frame) {
        const auto expected = frame < 30 ? at(source, frame) : frame >= 42 ? at(source, frame - 12)
            : QPair<QString, qint64>{donor.source.assetId, 13 + (3 + frame - 30) * 2 / 5};
        require(at(sequence, frame) == expected, "insert sampling phase differs from independent piecewise edit");
    }
    require(sequence.audioTracks[0].clips.size() == 2 && sequence.audioTracks[0].clips[0].window->last == 24021
        && sequence.audioTracks[0].clips[1].startSample == 33634 && sequence.audioTracks[0].clips[1].window->first == 24021, "insert audio rounded source trim or shifted twice");
    require(sequence.subtitleBindings.size() == 2 && sequence.subtitleBindings[0].sourceOutMilliseconds == 501
        && sequence.subtitleBindings[1].sourceInMilliseconds == 501 && sequence.subtitleBindings[1].startSample == 33658
        && sequence.subtitleBindings[1].timelineDigest == QString(64, '0'), "subtitle split did not preserve source millisecond alignment");
    require(sequence.graphicTracks[0].clips.size() == 2 && sequence.annotations == source.annotations
        && sequence.groups[0].memberIds.size() == 8 && !sequence.groups[0].memberIds.contains(sequence.videoTracks[0].clips.last().id), "insert grouping/annotation/copy scope wrong");
    require(apply(source, values).sequence == sequence, "preview and application identities differ");
    values.rippleIds.clear(); const auto local = apply(source, values).sequence;
    require(local.audioTracks == source.audioTracks && local.graphicTracks == source.graphicTracks && local.subtitleBindings == source.subtitleBindings, "unselected tracks moved");
    values.operation = "overwrite"; const auto overwritten = apply(source, values).sequence;
    for (qint64 frame = 0; frame < 100; ++frame) {
        const auto expected = frame < 30 || frame >= 42 ? at(source, frame)
            : QPair<QString, qint64>{donor.source.assetId, 13 + (3 + frame - 30) * 2 / 5};
        require(at(overwritten, frame) == expected, "overwrite changed outside interval or reset source phase");
    }
    require(overwritten.audioTracks == source.audioTracks && overwritten.groups[0].memberIds.size() == 5, "overwrite affected unrelated track or lost surviving membership");
    values.length = 100; values.position = 0;
    const auto entire = apply(source, values).sequence;
    require(entire.videoTracks[0].clips.size() == 1 && entire.groups[0].memberIds.size() == 3
        && !entire.groups[0].memberIds.contains(source.videoTracks[0].clips[0].id), "full overwrite left dangling group member");
    values = request(source, "insert"); values.sourceId = source.videoTracks[0].clips[0].id;
    const auto self = apply(source, values).sequence;
    for (qint64 frame = 0; frame < 112; ++frame) {
        const auto expected = frame < 30 ? at(source, frame) : frame >= 42 ? at(source, frame - 12) : at(source, 3 + frame - 30);
        require(at(self, frame) == expected, "same-track insertion read already shifted donor");
    }
    std::cout << "PASS exact insert/overwrite sample mapping, selected-track gaps, subtitle precision, stable IDs, groups and annotations\n";
}
void copyingReplacingAndBounds()
{
    auto source = model(); auto values = request(source, "copy"); values.position = 120;
    auto result = apply(source, values).sequence;
    require(result.videoTracks[0].clips[0] == source.videoTracks[0].clips[0] && result.groups == source.groups, "independent copy altered source grouping");
    source.lockedIds = {source.videoTracks[1].id}; result = apply(source, values).sequence;
    require(result.lockedIds.contains(result.videoTracks[0].clips.last().id) && result.videoTracks[1] == source.videoTracks[1], "copy from locked source lost protection or changed source");
    source.lockedIds.clear(); values = request(source, "replace"); values.targetId = source.videoTracks[0].clips[0].id; values.position = 0;
    values.preserveDuration = true; values.length = 110;
    result = apply(source, values).sequence;
    require(result.videoTracks[0].clips.size() == 1 && result.videoTracks[0].clips[0].id == values.targetId
        && sequenceVideoFrameCount(result.videoTracks[0].clips[0], result.frameRate) == 100 && result.groups == source.groups, "duration-preserving replacement lost target identity");
    for (qint64 frame = 0; frame < 100; ++frame) require(at(result, frame).second == 13 + (3 + frame) * 2 / 5, "replacement changed source selection phase");
    values.preserveDuration = false; values.length = 12; result = apply(source, values).sequence;
    require(sequenceVideoFrameCount(result.videoTracks[0].clips[0], result.frameRate) == 12 && at(result, 12).first.isEmpty(), "source-duration replacement silently padded target");
    SequenceAssemblyPlan preserved; preserved.sequence = result; QString error;
    const auto reject = [&](const EditSequenceDraft& s, const SequenceAssemblyRequest& r) {
        require(!planSequenceAssembly(s, r, &preserved, &error) && preserved.sequence == result && !error.isEmpty(), "rejected assembly changed output");
    };
    values.preserveDuration = true; reject(source, values);
    values = request(source, "copy"); reject(source, values); // 同轨画面重叠。
    for (auto kind : {"insert", "overwrite", "replace"}) {
        auto locked = source; locked.lockedIds = {source.videoTracks[0].clips[0].id}; values = request(source, kind);
        if (values.operation == "replace") { values.position = 0; values.targetId = source.videoTracks[0].clips[0].id; }
        reject(locked, values);
    }
    values = request(source, "insert"); auto locked = source; locked.lockedIds = {source.audioTracks[0].id}; values.rippleIds = {source.audioTracks[0].id}; reject(locked, values);
    values.rippleIds = {id()}; reject(source, values); values.rippleIds = {source.videoTracks[0].id}; reject(source, values);
    values.rippleIds.clear(); values.targetTrackId = source.audioTracks[0].id; reject(source, values);
    values = request(source, "copy"); values.position = std::numeric_limits<qint64>::max(); reject(source, values);
    values.position = 120; values.sourceOffset = std::numeric_limits<qint64>::max(); reject(source, values);
    // 低帧率量化后的来源转换为高帧率再复制，保留其原有精确基准，不能伪造当前帧率的时长。
    auto slow = model(); slow.groups[0].memberIds.removeAll(slow.videoTracks[0].clips[0].id);
    slow.videoTracks[0].clips.clear(); slow.videoTracks[1].clips[0].sourceIn = 0; slow.videoTracks[1].clips[0].sourceOut = 17;
    slow.frameRate = {25, 1}; EditSequenceDraft fast; QStringList notices;
    require(planSequenceFormat(slow, {1920, 1080, 2, {240, 1}}, &fast, &notices, &error), error);
    values = request(fast, "copy"); values.sourceOffset = 0; values.length = sequenceVideoFrameCount(fast.videoTracks[1].clips[0], fast.frameRate); values.position = 0;
    result = apply(fast, values).sequence;
    for (qint64 frame = 0; frame < values.length; ++frame)
        require(at(result, frame).second == sequenceVideoSourcePosition(fast.videoTracks[1].clips[0], fast.frameRate, frame), "copy lost low-rate timing basis");
    std::cout << "PASS independent copy, inherited lock, both replacement durations, protected targets, atomic rejections and converted source anchors\n";
}
void audioAndGraphicEdits()
{
    auto source = model(); auto donor = source.audioTracks[0].clips[0]; donor.id = id(); donor.startSample = 120000;
    source.audioTracks.append({id(), "声音来源", false, {donor}});
    SequenceAssemblyRequest values{"overwrite", donor.id, source.audioTracks[0].id, {}, 1001, 2003, 1124, false, {}};
    auto result = apply(source, values).sequence;
    const auto& clips = result.audioTracks[0].clips;
    require(clips.size() == 3 && clips[0].window->last == 1121 && clips[1].window->first == 3124
        && clips[1].startSample == 3127 && clips[2].window->first == 1001 && clips[2].window->last == 3004, "audio overwrite restarted source rate or lost exact boundaries");
    values.operation = "copy"; values.position = 100; result = apply(source, values).sequence;
    require(result.audioTracks[0].clips.size() == 2 && result.audioTracks[0].clips[0] == source.audioTracks[0].clips[0], "audio overlap was incorrectly treated as replacement");
    auto g = source.graphicTracks[0].clips[0]; g.id = id(); g.start = {3, 1}; g.end = {4, 1}; g.color = "#FFFF0000";
    source.graphicTracks.append({id(), "图形来源", true, {g}});
    values = {"overwrite", g.id, source.graphicTracks[0].id, {}, 2, 12, 30, false, {}};
    result = apply(source, values).sequence;
    require(result.graphicTracks[0].clips.size() == 3 && result.graphicTracks[0].clips[0].start == media::FrameBoundary{0, 1}
        && result.graphicTracks[0].clips[1].end == media::FrameBoundary{2, 1}
        && result.graphicTracks[0].clips[2].color == g.color, "graphic overwrite changed outer boundaries or style");
    std::cout << "PASS sample-accurate audio overwrite, intentional audio overlay and graphic partial replacement\n";
}
QVariantMap values(const SequenceAssemblyRequest& r)
{ return {{"operation", r.operation}, {"sourceId", r.sourceId}, {"targetTrackId", r.targetTrackId}, {"targetId", r.targetId},
    {"sourceOffset", QString::number(r.sourceOffset)}, {"length", QString::number(r.length)}, {"position", QString::number(r.position)},
    {"preserveDuration", r.preserveDuration}, {"rippleIds", r.rippleIds}}; }
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, path;
    Fixture() {
        ProjectRepository repo; ProjectInfo info; ProjectDraft draft; QString error;
        require(repo.setLibraryRoot(root.path(), &error) && repo.createProject("片段组装", {}, "series", &info, &error) && repo.loadDraft(&draft, &error), error);
        auto s = model(); s.episodeId = draft.episodes[0].id; draft.editSequences = {s};
        require(repo.saveDraft(draft, &error), error); repo.closeProject(); path = info.path; version = s.versionId;
        require(c.setLibraryRoot(root.path()) && c.openProject(path), c.errorMessage());
    }
    QVariantMap baseline() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() { EditSequenceDraft s; QString error; require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(baseline()["sequence"].toMap())).toJson(), &s, &error), error); return s; }
};
void persistenceAndConfirmation()
{
    Fixture f; auto& c = f.c; const auto original = f.sequence(); const auto originalHistory = c.editSequenceHistory(f.baseline());
    auto r = request(original, "insert"); r.rippleIds = {original.audioTracks[0].id, original.subtitleBindings[0].id};
    auto input = values(r); auto baseline = f.baseline();
    auto preview = c.previewEditSequenceAssembly(baseline, input); require(preview["ready"].toBool() && preview["canApply"].toBool(), preview["error"].toString());
    require(f.sequence() == original && c.editSequenceHistory(baseline) == originalHistory && !c.applyEditSequenceAssembly(baseline, input, {}), "preview wrote state");
    auto changed = input; changed["position"] = "31"; require(!c.applyEditSequenceAssembly(baseline, changed, preview["confirmation"].toString()), "changed request used old confirmation");
    for (const auto* key : {"sourceOffset", "length", "position"}) {
        auto invalid = input; invalid[key] = "1.0"; require(!c.previewEditSequenceAssembly(baseline, invalid)["ready"].toBool(), "invalid unit accepted");
    }
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.path + "/project.sqlite", [&](auto& db) { sql(db, QString("CREATE TRIGGER assembly_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applyEditSequenceAssembly(baseline, input, preview["confirmation"].toString()) && f.sequence() == original
            && c.editSequenceHistory(baseline) == originalHistory, "failed assembly consumed history or partially wrote");
        database(f.path + "/project.sqlite", [](auto& db) { sql(db, "DROP TRIGGER assembly_failure"); });
    }
    require(c.applyEditSequenceAssembly(baseline, input, preview["confirmation"].toString()), c.errorMessage()); const auto saved = f.sequence();
    require(saved.audioTracks[0].clips.size() == 2 && saved.subtitleBindings.size() == 2, "controller discarded QStringList ripple selection");
    require(!c.applyEditSequenceAssembly(baseline, input, preview["confirmation"].toString()), "duplicate apply accepted");
    require(c.undoEditSequence(f.baseline()) && f.sequence().videoTracks == original.videoTracks
        && c.redoEditSequence(f.baseline()) && f.sequence().videoTracks == saved.videoTracks, c.errorMessage());
    const auto copy = c.copyEditSequence(f.baseline(), "独立副本"); require(!copy.isEmpty(), c.errorMessage());
    const auto independent = c.editSequenceSnapshot(copy)["sequence"];
    input = values(request(saved, "overwrite")); baseline = f.baseline(); preview = c.previewEditSequenceAssembly(baseline, input);
    require(c.applyEditSequenceAssembly(baseline, input, preview["confirmation"].toString()) && c.editSequenceSnapshot(copy)["sequence"] == independent, c.errorMessage());
    const auto after = f.sequence(); baseline = f.baseline(); preview = c.previewEditSequenceAssembly(baseline, values(r));
    require(c.closeProject() && c.openProject(f.path) && f.sequence() == after, c.errorMessage());
    require(!c.applyEditSequenceAssembly(baseline, values(r), preview["confirmation"].toString()), "reopened session reused old preview");
    ProjectInfo info; ProjectDraft draft; QString error; require(c.captureEditSequence(f.baseline(), &info, &draft, &error) && c.closeProject(), error);
    ProjectInfo restored; const auto package = f.root.filePath("assembly.sfpackage");
    require(ProjectPackageService::createPackage(info, package, {}, &error) && ProjectPackageService::restorePackage(package, f.root.path(), &restored, &error)
        && c.openProject(restored.path) && f.sequence() == after, error + c.errorMessage());
    require(c.undoEditSequence(f.baseline()) && c.redoEditSequence(f.baseline()) && f.sequence().videoTracks == after.videoTracks, c.errorMessage());
    std::cout << "PASS bound preview, parameter rejection, two transaction failures, undo/redo, independent version, stale session and package restore\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { insertionAndOverwrite(); copyingReplacingAndBounds(); audioAndGraphicEdits(); persistenceAndConfirmation(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
