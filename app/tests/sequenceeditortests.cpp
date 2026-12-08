#include "../src/media/sequencesourcecontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/project/projectcontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QSqlError>
#include <QSqlQuery>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <iostream>
#include <functional>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool condition, const QString& message, std::source_location at = std::source_location::current())
{ if (!condition) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed() < 30000) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); }
    require(done(), "operation timed out");
}
QByteArray bytes(const QString& path)
{ QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
void sql(const QString& path, const QString& command)
{
    const auto name = QUuid::createUuid().toString();
    { auto db = QSqlDatabase::addDatabase("QSQLITE", name); db.setDatabaseName(path);
      require(db.open(), db.lastError().text()); QSqlQuery query(db); require(query.exec(command), query.lastError().text()); }
    QSqlDatabase::removeDatabase(name);
}
struct Fixture {
    QTemporaryDir root;
    ProjectController project;
    media::SequenceSourceController source;
    QString version, shot, wave;
    explicit Fixture(const QString& worker, media::FrameRate rate = {25, 1}) : source(&project, nullptr, worker)
    {
        require(project.setLibraryRoot(root.filePath("library")) && project.createProject("Editor", {}, "series")
            && project.createScene() && project.createShot(project.scenes()[0].toMap()["id"].toString()), project.errorMessage());
        shot = project.shots()[0].toMap()["id"].toString();
        wave = root.filePath("original.wav"); require(writeSilentWave(wave, 1200), "write real WAV");
        require(project.importShotMediaAsset(shot, "audio", QUrl::fromLocalFile(wave), "audio_other"), project.errorMessage());
        version = project.createEditSequence(project.editSequenceSnapshot(), "First cut", "中文", rate.numerator, rate.denominator, 320, 180);
        require(!version.isEmpty(), project.errorMessage());
    }
    QVariantMap baseline() { return project.editSequenceSnapshot(version); }
    EditSequenceDraft sequence()
    {
        ProjectInfo info; ProjectDraft draft; QString error;
        require(project.captureEditSequence(baseline(), &info, &draft, &error), error);
        for (const auto& s : draft.editSequences) if (s.versionId == version) return s;
        throw std::runtime_error("missing sequence");
    }
    void complete(const QString& status = "completed")
    { waitFor([&] { return !source.busy(); }); require(source.status() == status, source.message()); require(!project.audioIoBusy(), "busy lock leaked"); }
    void add(const QString& type, double start = 0, int stream = 0)
    {
        const auto s = sequence(); const auto choices = source.choices(baseline(), type);
        require(!choices.empty(), "no real source choices");
        require(source.add(baseline(), type == "audio" ? s.audioTracks[0].id : s.videoTracks[0].id,
            choices[0].toMap()["key"].toString(), stream, start), source.message());
    }
};
void editingAndRollback(const QString& worker)
{
    Fixture f(worker); auto& p = f.project; const auto original = bytes(f.wave);
    f.add("audio"); f.complete(); auto initial = f.sequence(); auto clip = initial.audioTracks[0].clips[0];
    require(clip.sourceSampleRate == 16000 && clip.sourceSampleCount == 19200 && clip.sourceOut == 19200
        && !clip.source.probeRevisionId.isEmpty(), "actual probe not retained");
    require(!p.editSequences()[0].toMap()["issues"].toList().empty(), "unknown source rights hidden");
    auto base = f.baseline();
    require(p.changeEditSequenceClip(base, clip.id, {{"sourceIn", "1600"}, {"sourceOut", "16000"}, {"start", "48000"}, {"gainDb", "-6"}, {"muted", true}}), p.errorMessage());
    auto edited = f.sequence(); const auto& c = edited.audioTracks[0].clips[0];
    require(c.sourceIn == 1600 && c.sourceOut == 16000 && c.startSample == 48000 && c.gainDb == -6 && c.muted
        && edited.revisionId != initial.revisionId, "clip edits missing");
    require(!p.renameEditSequence(base, "stale"), "old revision overwrote saved edits");
    for (const auto& fields : QList<QVariantMap>{{{"sourceIn", -1}}, {{"sourceOut", 19201}}, {{"sourceOut", 1600}},
            {{"start", .5}}, {{"start", true}}, {{"gainDb", 13}}, {{"sourceIn", ""}}, {{"unexpected", 1}}}) {
        require(!p.changeEditSequenceClip(f.baseline(), clip.id, fields) && f.sequence() == edited, "invalid edit changed sequence");
    }
    require(p.undoEditSequence(f.baseline()) && sameSequenceContent(f.sequence(), initial), "real recording trim/gain/mute undo lost content");
    require(p.redoEditSequence(f.baseline()) && sameSequenceContent(f.sequence(), edited) && bytes(f.wave) == original,
        "real recording redo changed media or restored wrong sample range");
    require(p.addEditSequenceTrack(f.baseline(), "audio", "Effects"), p.errorMessage());
    const auto addedTrack = f.sequence().audioTracks[1].id;
    require(p.changeEditSequenceTrack(f.baseline(), addedTrack, "Silent effects", false, -1), p.errorMessage());
    require(f.sequence().audioTracks[0].id == addedTrack && f.sequence().audioTracks[0].muted, "track order/mute lost");
    require(!p.changeEditSequenceTrack(f.baseline(), addedTrack, "bad", true, -1), "out-of-range track order accepted");
    const auto beforeCopy = f.sequence(); const auto copy = p.copyEditSequence(f.baseline(), "Independent cut");
    require(!copy.isEmpty(), p.errorMessage());
    require(!p.removeEditSequenceTrack(f.baseline(), addedTrack, false), "unconfirmed removal accepted");
    require(p.removeEditSequenceTrack(f.baseline(), addedTrack, true), p.errorMessage());
    const auto database = QDir(p.currentProjectPath()).filePath("project.sqlite");
    const auto saved = f.sequence(); base = f.baseline();
    sql(database, "CREATE TRIGGER editor_fail BEFORE INSERT ON edit_sequence_versions BEGIN SELECT RAISE(ABORT,'test write failure'); END");
    require(!p.renameEditSequence(base, "must rollback") && f.sequence() == saved && f.baseline() == base,
        "failed save changed memory/revision");
    sql(database, "DROP TRIGGER editor_fail");
    require(p.renameEditSequence(base, "First cut renamed"), p.errorMessage());
    require(p.removeEditSequenceClip(f.baseline(), clip.id, true), p.errorMessage());
    require(f.sequence().audioTracks[0].clips.empty() && bytes(f.wave) == original, "remove touched source");
    const auto path = p.currentProjectPath(); base = f.baseline();
    require(p.closeProject() && p.openProject(path), p.errorMessage());
    require(!p.renameEditSequence(base, "reopened stale"), "reopened stale window accepted");
    const auto copyMap = p.editSequenceSnapshot(copy)["sequence"].toMap();
    require(copyMap["parentVersionId"].toString() == f.version && copyMap["sequenceId"].toString() == beforeCopy.sequenceId
        && copyMap["audioTracks"].toList().size() == 2, "independent copy/reopen lost");
    require(f.sequence().name == "First cut renamed", "failed save leaked into disk");
    const auto episode = p.currentEpisodeId(); base = f.baseline();
    require(p.createEpisode("Other") && !p.renameEditSequence(base, "wrong episode") && p.editSequences().empty(), "episode isolation failed");
    require(p.selectEpisode(episode), p.errorMessage());
    base = f.baseline(); require(p.renameProject("Changed") && p.renameProject("Editor"), p.errorMessage());
    require(!p.renameEditSequence(base, "restored old window"), "same-value context revived");
}
void asynchronousFailures(const QString& worker)
{
    Fixture f(worker); auto original = f.sequence();
    f.add("audio"); f.source.cancel(); f.complete("cancelled"); require(f.sequence() == original, "cancel published clip");
    f.add("audio", 0, 1); f.complete("failed"); require(f.sequence() == original, "wrong stream published clip");
    f.add("audio"); f.complete();
    auto& p = f.project; const auto s = f.sequence(); auto base = f.baseline();
    const auto choices = f.source.choices(base, "audio");
    require(p.renameEditSequence(base, "New revision"), p.errorMessage());
    require(!f.source.add(base, s.audioTracks[0].id, choices[0].toMap()["key"].toString(), 0, 0), "stale job started");
    // 同大小原件篡改必须拒绝，不能把旧登记摘要贴到新素材上。
    const auto asset = p.mediaAssets()[0].toMap();
    const auto originalPath = QDir(p.currentProjectPath()).filePath(asset["relativePath"].toString());
    QFile media(originalPath); require(media.open(QIODevice::ReadWrite) && media.seek(45) && media.write("x", 1) == 1, media.errorString()); media.close();
    const auto before = f.sequence(); f.add("audio", 96000); f.complete("failed"); require(f.sequence() == before, "tampered source published");
}
void actualVideo(const QString& worker, const QString& ffmpeg)
{
    Fixture f(worker); auto& p = f.project;
    const auto video = f.root.filePath("tagged.mp4");
    QProcess encoder; encoder.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "color=c=red:s=160x90:r=25:d=1",
        "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:v", "libopenh264", "-pix_fmt", "yuv420p", "-colorspace", "bt709", "-color_primaries", "bt709",
        "-color_trc", "bt709", "-color_range", "tv", "-chroma_sample_location", "left", video});
    require(encoder.waitForFinished(30000) && encoder.exitCode() == 0, QString::fromUtf8(encoder.readAllStandardError()));
    require(p.importShotMediaAsset(f.shot, "video", QUrl::fromLocalFile(video), "video_reference"), p.errorMessage());
    f.add("video"); f.complete(); auto seq = f.sequence(); const auto clip = seq.videoTracks[0].clips[0];
    require(clip.sourceFrameCount == 25 && clip.shotId == f.shot, "actual frame count/shot lost");
    f.add("video"); f.complete("failed"); require(f.sequence() == seq, "video overlap accepted");
    f.add("video", 25); f.complete();
    require(!p.changeEditSequenceClip(f.baseline(), clip.id, {{"start", 1}}), "move into adjacent clip accepted");
    require(p.changeEditSequenceClip(f.baseline(), clip.id, {{"sourceIn", 2}, {"sourceOut", 20}, {"start", 2}}), p.errorMessage());
    f.version = p.createEditSequence(p.editSequenceSnapshot(), "Different rate", "中文", 30000, 1001, 180, 320);
    require(!f.version.isEmpty(), p.errorMessage()); f.add("video"); f.complete();
    const auto converted = f.sequence().videoTracks[0].clips[0];
    require(converted.sourceRate == media::FrameRate{25, 1} && converted.sourceIn == 0 && converted.sourceOut == 25
        && sequenceVideoFrameCount(converted, {30000, 1001}) == 30, "mixed-rate import changed native frames or timeline duration");
}
void timecodeVideoEdits(const QString& worker, const QString& ffmpeg)
{
    Fixture f(worker, {30000, 1001}); auto& p = f.project;
    const auto video = f.root.filePath("fractional.mp4");
    QProcess encoder; encoder.start(ffmpeg, {"-v", "error", "-f", "lavfi", "-i", "color=c=blue:s=160x90:r=30000/1001:d=1",
        "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:v", "libopenh264", "-pix_fmt", "yuv420p", "-colorspace", "bt709", "-color_primaries", "bt709",
        "-color_trc", "bt709", "-color_range", "tv", "-chroma_sample_location", "left", video});
    require(encoder.waitForFinished(30000) && encoder.exitCode() == 0, QString::fromUtf8(encoder.readAllStandardError()));
    const auto original = bytes(video);
    require(p.importShotMediaAsset(f.shot, "video", QUrl::fromLocalFile(video), "video_reference"), p.errorMessage());
    f.add("video"); f.complete(); const auto clip = f.sequence().videoTracks[0].clips[0];
    require(clip.sourceFrameCount == 30 && clip.sourceRate == media::FrameRate{30000, 1001}, "fractional source facts missing");
    const auto copy = p.copyEditSequence(f.baseline(), "Before timecode edit"); require(!copy.isEmpty(), p.errorMessage());
    const auto input = p.convertSequencePosition("00:00:00;01", 30000, 1001, "df", "frames");
    const auto output = p.convertSequencePosition("00:00:00;29", 30000, 1001, "df", "frames");
    const auto start = p.convertSequencePosition("00:01:00;02", 30000, 1001, "df", "frames");
    require(input["ok"].toBool() && output["ok"].toBool() && start["ok"].toBool(), "timecode rejected");
    require(p.changeEditSequenceClip(f.baseline(), clip.id, {{"sourceIn", input["text"]}, {"sourceOut", output["text"]}, {"start", start["text"]}}), p.errorMessage());
    const auto edited = f.sequence(); const auto& changed = edited.videoTracks[0].clips[0];
    require(changed.sourceIn == 1 && changed.sourceOut == 29 && changed.startFrame == 1800 && bytes(video) == original, "DF edit moved wrong frame or changed source");
    const auto database = QDir(p.currentProjectPath()).filePath("project.sqlite");
    sql(database, "CREATE TRIGGER timecode_fail BEFORE INSERT ON edit_sequence_versions BEGIN SELECT RAISE(ABORT,'timecode test failure'); END");
    require(!p.changeEditSequenceClip(f.baseline(), clip.id, {{"start", 1801}}) && f.sequence() == edited, "failed one-frame save changed current state");
    sql(database, "DROP TRIGGER timecode_fail");
    require(p.changeEditSequenceClip(f.baseline(), clip.id, {{"start", 1801}}), p.errorMessage());
    const auto path = p.currentProjectPath(); require(p.closeProject() && p.openProject(path), p.errorMessage());
    const auto persisted = f.sequence().videoTracks[0].clips[0];
    require(persisted.startFrame == 1801 && p.convertSequencePosition(QString::number(persisted.startFrame), 30000, 1001, "frames", "df")["text"] == "00:01:00;03", "one-frame DF position not preserved after reopen");
    const auto originalClip = p.editSequenceSnapshot(copy)["sequence"].toMap()["videoTracks"].toList()[0].toMap()["clips"].toList()[0].toMap();
    require(originalClip["startFrame"].toLongLong() == 0 && originalClip["sourceIn"].toLongLong() == 0, "independent version changed");
}
void adoptedLanguage(const QString& worker)
{
    Fixture f(worker); auto& p = f.project; media::DialogueAudioController audio(&p);
    QString chinese, candidate;
    for (const auto& language : {QStringLiteral("中文"), QStringLiteral("English")}) {
        require(p.saveDialogueLine(p.newDialogueSnapshot(), {{"text", "hello"}, {"language", language}, {"speakerKind", "narration"}}), p.errorMessage());
        const auto line = p.dialogueLines().last().toMap()["id"].toString();
        require(audio.importRecording(line, QUrl::fromLocalFile(f.wave), "Take", "original silence", "unknown", {}), audio.message());
        waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
        const auto id = p.dialogueAudioSnapshot(line)["candidates"].toList()[0].toMap()["id"].toString();
        require(p.editDialogueAudio(p.dialogueAudioSnapshot(line), id, {{"status", "accepted"}, {"clipStartSeconds", .1}, {"clipEndSeconds", .8}}), p.errorMessage());
        if (language == QStringLiteral("中文")) { chinese = line; candidate = id; }
    }
    const auto choices = f.source.choices(f.baseline(), "audio");
    require(choices.size() == 2, "candidate asset escaped as an independent or wrong-language recording: " + QString::number(choices.size()));
    const auto key = "dialogue:" + chinese + ":" + candidate;
    require(choices[0].toMap()["key"] == key, "adopted Chinese recording missing");
    require(f.source.add(f.baseline(), f.sequence().audioTracks[0].id, key, 0, 0), f.source.message()); f.complete();
    const auto clip = f.sequence().audioTracks[0].clips[0];
    require(clip.dialogueId == chinese && clip.candidateId == candidate && clip.sourceIn == 1600 && clip.sourceOut == 12800,
        "candidate relationship/trim lost");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SequenceEditorTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.filePath("user"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.filePath("system"));
    try {
        require(argc == 3, "expected worker and FFmpeg paths");
        const auto worker = QString::fromLocal8Bit(argv[1]), ffmpeg = QString::fromLocal8Bit(argv[2]);
        editingAndRollback(worker); asynchronousFailures(worker); actualVideo(worker, ffmpeg); timecodeVideoEdits(worker, ffmpeg); adoptedLanguage(worker);
        std::cout << "Real source editing, rollback, cancellation, language isolation and reopen passed.\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
