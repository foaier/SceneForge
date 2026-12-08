#include "../src/project/projectcontroller.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencetiming.h"
#include "../src/project/sequencemove.h"
#include "../src/project/sequencesubtitles.h"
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
void sql(QSqlDatabase& db, const QString& text) { QSqlQuery q(db); require(q.exec(text), q.lastError().text()); }
EditSequenceDraft mixedSequence()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "混合帧率"; s.language = "中文"; s.frameRate = {60000, 1001};
    SequenceVideoClip a; a.id = id(); a.source = {id(), QString(64, 'a'), id(), 0}; a.sourceRate = {24000, 1001};
    a.sourceFrameCount = 1000; a.sourceIn = 7; a.sourceOut = 47; a.startFrame = 300;
    a.timing = captureSequenceVideoTiming(a, s.frameRate);
    auto b = a; b.id = id(); b.startFrame = 800; b.timing.reset(); b.timing = captureSequenceVideoTiming(b, s.frameRate);
    s.videoTracks = {{id(), "画面", true, {a, b}}};
    SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 1};
    audio.sourceSampleRate = 44100; audio.sourceSampleCount = 100000; audio.sourceIn = 7; audio.sourceOut = 44007; audio.startSample = 240240;
    s.audioTracks = {{id(), "对白", false, {audio}}};
    SequenceGraphicClip graphic; graphic.id = id(); graphic.name = "精确标题"; graphic.kind = "rectangle";
    graphic.start = {1, 3}; graphic.end = {8, 3};
    s.graphicTracks = {{id(), "标题", true, {graphic}}};
    s.subtitleBindings = {{id(), id(), id(), QString(64, 'c'), 123, 523, 240241}};
    s.annotations = {{id(), "marker", "不跟随", {}, {5, 1}, false}};
    s.groups = {{id(), id(), "场次单元", "custom", {}, {a.id, audio.id, graphic.id}}};
    QString error; require(validateEditSequence(s, &error), error); return s;
}
QStringList contentIds(const EditSequenceDraft& s)
{ QStringList ids; for (const auto& item : sequenceMoveItems(s)) ids.append(item.id); return ids; }
void exactMixedMovement()
{
    const auto original = mixedSequence(); QString error; SequenceMovePlan plan;
    const auto ids = contentIds(original);
    require(planSequenceMove(original, ids, 1, &plan, &error), error);
    require(plan.moved == 5 && plan.skipped == 0, "unexpected move selection");
    auto expected = original; auto& video = expected.videoTracks[0].clips;
    for (auto& clip : video) { const auto before = clip.startFrame; ++clip.startFrame; moveSequenceVideoTiming(&clip, before, expected.frameRate); }
    expected.audioTracks[0].clips[0].startSample += 801;
    expected.graphicTracks[0].clips[0].start = {21001, 60000};
    expected.graphicTracks[0].clips[0].end = {53667, 20000};
    expected.subtitleBindings[0].startSample += 801; expected.subtitleBindings[0].timelineDigest = QString(64, '0');
    // 包括原生入出点、素材身份、帧率、增益、标记、分组和显示顺序的完整比较。
    require(plan.sequence == expected, "mixed move altered source content, duration, anchors or organization");
    require(plan.notices.join('\n').contains("场次单元"), "group impact missing");
    require(planSequenceMove(plan.sequence, ids, -1, &plan, &error), error);
    auto undone = original; undone.subtitleBindings[0].timelineDigest = QString(64, '0');
    require(plan.sequence == undone, "opposite moves drifted exact positions");
    for (int step = 0; step < 30; ++step) {
        require(planSequenceMove(plan.sequence, ids, 1, &plan, &error)
            && planSequenceMove(plan.sequence, ids, -1, &plan, &error), error);
    }
    require(plan.sequence == undone, "repeated movement drifted exact anchors");
    QByteArray bytes; EditSequenceDraft decoded;
    require(encodeEditSequence(plan.sequence, &bytes, &error) && decodeEditSequence(bytes, &decoded, &error) && decoded == plan.sequence, error);
    require(planSequenceMove(original, {original.subtitleBindings[0].id}, 1, &plan, &error), error);
    require(sequenceTimelineDigest(original) == sequenceTimelineDigest(plan.sequence)
        && plan.sequence.subtitleBindings[0].timelineDigest == QString(64, '0'), "subtitle-only move retained old confirmation");
    std::cout << "PASS mixed native rates, exact anchors, sample rounding, reversal, source preservation and subtitle reconfirmation\n";
}
void locksAndRejectedPlans()
{
    auto source = mixedSequence(); QString error; SequenceMovePlan plan;
    source.audioTracks[0].clips[0].startSample = 1000000;
    const auto videoId = source.videoTracks[0].clips[0].id, audioId = source.audioTracks[0].clips[0].id;
    source.lockedIds = {videoId, source.graphicTracks[0].id, source.subtitleBindings[0].id};
    require(planSequenceMove(source, contentIds(source), 5, &plan, &error), error);
    require(plan.moved == 2 && plan.skipped == 3 && plan.changes.size() == 5, "locked items not explicitly skipped");
    require(plan.sequence.videoTracks[0].clips[0] == source.videoTracks[0].clips[0]
        && plan.sequence.graphicTracks == source.graphicTracks && plan.sequence.subtitleBindings == source.subtitleBindings
        && plan.sequence.lockedIds == source.lockedIds, "protected content changed");
    require(planSequenceMove(source, {videoId}, 5, &plan, &error) && plan.moved == 0 && plan.skipped == 1 && plan.sequence == source, "all locked plan changed state");
    const auto preserved = plan.sequence;
    for (const auto& selection : {QStringList{}, QStringList{audioId, audioId}, QStringList{id()}, QStringList{source.audioTracks[0].id}})
        require(!planSequenceMove(source, selection, 1, &plan, &error) && plan.sequence == preserved, "invalid selection changed output");
    for (const qint64 offset : {qint64(0), qint64(-100000), std::numeric_limits<qint64>::max(), std::numeric_limits<qint64>::min()})
        require(!planSequenceMove(source, {audioId}, offset, &plan, &error) && plan.sequence == preserved, "invalid time changed output");
    // 未锁片段向前移会撞上锁定片段，必须拒绝整次，不能移动声音后才失败。
    require(!planSequenceMove(source, {source.videoTracks[0].clips[1].id, audioId}, -450, &plan, &error)
        && plan.sequence == preserved, "collision partially applied");
    std::cout << "PASS inherited/self/subtitle locks, explicit skips, all-locked no-op and atomic bounds/collision rejection\n";
}
QVariantMap graphicValues(int start)
{
    return {{"alignment", "center"}, {"bold", false}, {"color", "#FFFF0000"}, {"end", QString::number(start + 50)}, {"fontFamily", ""},
        {"fontSize", .08}, {"height", 1.0}, {"kind", "rectangle"}, {"mode", "frames"}, {"name", "移动样例"},
        {"start", QString::number(start)}, {"text", ""}, {"width", 1.0}, {"x", 0.0}, {"y", 0.0}};
}
struct Fixture {
    QTemporaryDir root; ProjectController c; QString version, path, track, first, second;
    Fixture() {
        require(c.setLibraryRoot(root.path()) && c.createProject("跨轨移动", {}, "series"), c.errorMessage());
        version = c.createEditSequence(c.editSequenceSnapshot(), "原版", "中文", 25, 1, 320, 180); require(!version.isEmpty(), c.errorMessage());
        path = c.currentProjectPath(); require(c.addEditSequenceTrack(snapshot(), "graphic", "画面叠加"), c.errorMessage());
        track = sequence().graphicTracks[0].id;
        require(c.saveEditSequenceGraphic(snapshot(), track, {}, graphicValues(25)), c.errorMessage()); first = sequence().graphicTracks[0].clips[0].id;
        require(c.saveEditSequenceGraphic(snapshot(), track, {}, graphicValues(100)), c.errorMessage()); second = sequence().graphicTracks[0].clips[1].id;
        require(c.setEditSequenceLocked(snapshot(), first, true), c.errorMessage());
    }
    QVariantMap snapshot() { return c.editSequenceSnapshot(version); }
    EditSequenceDraft sequence() {
        EditSequenceDraft s; QString error;
        require(decodeEditSequence(QJsonDocument(QJsonObject::fromVariantMap(snapshot()["sequence"].toMap())).toJson(), &s, &error), error); return s;
    }
};
void previewTransactionsAndPersistence()
{
    Fixture f; auto& c = f.c; const QStringList selected{f.first, f.second};
    const auto original = f.sequence(); const auto originalHistory = c.editSequenceHistory(f.snapshot());
    auto baseline = f.snapshot(); auto preview = c.previewEditSequenceMove(baseline, selected, "25");
    require(preview["ready"].toBool() && preview["canApply"].toBool() && preview["skipped"].toInt() == 1
        && preview["changes"].toList().size() == 2 && f.sequence() == original && c.editSequenceHistory(f.snapshot()) == originalHistory, "preview wrote state or missed skipped item");
    const auto key = preview["confirmation"].toString();
    require(!c.applyEditSequenceMove(baseline, selected, "25", {}) && !c.applyEditSequenceMove(baseline, selected, "26", key)
        && !c.applyEditSequenceMove(baseline, {f.second}, "25", key), "unconfirmed/changed request accepted");
    for (const auto& invalid : {"1.0", "+1", " 1", "01", "0", "-0", "999999999999999999999999"})
        require(!c.previewEditSequenceMove(baseline, selected, invalid)["ready"].toBool(), "noncanonical offset accepted");
    const auto allLocked = c.previewEditSequenceMove(baseline, {f.first}, "25");
    require(allLocked["ready"].toBool() && !allLocked["canApply"].toBool()
        && !c.applyEditSequenceMove(baseline, {f.first}, "25", allLocked["confirmation"].toString()), "all locked write accepted");
    for (const auto* table : {"edit_sequence_versions", "edit_sequence_history"}) {
        database(f.path + "/project.sqlite", [&](auto& db) { sql(db, QString("CREATE TRIGGER move_failure BEFORE INSERT ON %1 BEGIN SELECT RAISE(ABORT,'test'); END").arg(table)); });
        require(!c.applyEditSequenceMove(baseline, selected, "25", key) && f.sequence() == original
            && c.editSequenceHistory(f.snapshot()) == originalHistory, "failed transaction consumed content/history");
        database(f.path + "/project.sqlite", [](auto& db) { sql(db, "DROP TRIGGER move_failure"); });
    }
    const auto copy = c.copyEditSequence(f.snapshot(), "独立副本"); require(!copy.isEmpty(), c.errorMessage());
    require(!c.applyEditSequenceMove(baseline, selected, "25", key), "old context preview accepted");
    const auto copyBefore = c.editSequenceSnapshot(copy);
    baseline = f.snapshot(); preview = c.previewEditSequenceMove(baseline, selected, "25");
    require(c.applyEditSequenceMove(baseline, selected, "25", preview["confirmation"].toString()), c.errorMessage());
    const auto moved = f.sequence();
    require(moved.graphicTracks[0].clips[0] == original.graphicTracks[0].clips[0]
        && moved.graphicTracks[0].clips[1].start == media::FrameBoundary{5, 1}
        && c.editSequenceSnapshot(copy)["sequence"] == copyBefore["sequence"], "move changed protected object or independent version");
    require(c.undoEditSequence(f.snapshot()) && f.sequence().graphicTracks == original.graphicTracks, c.errorMessage());
    require(c.redoEditSequence(f.snapshot()) && f.sequence().graphicTracks == moved.graphicTracks, c.errorMessage());
    const auto stale = f.snapshot(); const auto stalePreview = c.previewEditSequenceMove(stale, selected, "25");
    ProjectInfo info; ProjectDraft draft; QString error; require(c.captureEditSequence(stale, &info, &draft, &error), error);
    require(c.closeProject() && c.openProject(f.path) && f.sequence().graphicTracks == moved.graphicTracks, c.errorMessage());
    require(!c.applyEditSequenceMove(stale, selected, "25", stalePreview["confirmation"].toString()), "reopened context reused preview");
    require(c.duplicateEpisode(c.currentEpisodeId()), c.errorMessage());
    QElapsedTimer timer; timer.start();
    while (c.saveStatus() != "saved" && c.saveStatus() != "failed" && timer.elapsed() < 10000) QCoreApplication::processEvents();
    require(c.saveStatus() == "saved", c.errorMessage());
    const auto episodeCopy = c.editSequences()[0].toMap()["graphicTracks"].toList()[0].toMap()["clips"].toList();
    require(episodeCopy[1].toMap()["start"].toMap()["numerator"].toString() == "5"
        && episodeCopy[1].toMap()["id"].toString() != f.second, "episode copy lost independent moved position");
    require(c.closeProject(), c.errorMessage()); ProjectInfo restored;
    require(ProjectPackageService::createPackage(info, f.root.filePath("moved.sfpackage"), {}, &error)
        && ProjectPackageService::restorePackage(f.root.filePath("moved.sfpackage"), f.root.path(), &restored, &error), error);
    require(c.openProject(restored.path) && c.selectEpisode(original.episodeId), c.errorMessage());
    require(f.sequence().graphicTracks == moved.graphicTracks && f.sequence().lockedIds == moved.lockedIds, "package lost position/protection");
    std::cout << "PASS request-bound preview, stale/session refusal, two failure points, undo/redo, independent versions/episodes, reopen and package\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try { exactMixedMovement(); locksAndRejectedPlans(); previewTransactionsAndPersistence(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
