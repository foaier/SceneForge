#include "../src/media/soundmixpreviewcontroller.h"
#include "../src/media/soundaudiocontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/media/soundmixsubtitles.h"
#include "../src/project/projectcontroller.h"
#include "videofixture.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed() < 15000) { QEventLoop loop; QTimer::singleShot(5, &loop, &QEventLoop::quit); loop.exec(); }
    require(done(), "async deadline");
}
QString id(const QVariantList& values) { return values.first().toMap().value("id").toString(); }
QByteArray read(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes) { QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "write fixture"); }
struct Fixture {
    project::ProjectController c;
    media::SoundAudioController audio{&c};
    media::DialogueAudioController dialogue{&c};
    media::SoundMixPreviewController preview{&c};
    QString scene, shot, cue, line, video, videoPath, audioPath;
    explicit Fixture(const QString& root) {
        QDir().mkpath(root); QString error;
        const auto movie = root + "/picture.mp4", wave = root + "/voice.wav";
        require(writeVideoFixture(movie, &error) && writeSilentWave(wave), error);
        require(c.setLibraryRoot(root + "/library") && c.createProject("Mix preview", {}, "series") && c.createScene(), c.errorMessage());
        scene = id(c.scenes()); require(c.createShot(scene), c.errorMessage()); shot = id(c.shots());
        require(c.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(movie), "video_reference"), c.errorMessage());
        const auto asset = c.mediaAssets().first().toMap(); video = asset.value("id").toString();
        videoPath = QDir(c.currentProjectPath()).filePath(asset.value("relativePath").toString());
        require(c.saveSoundCue(c.soundCueSnapshot(), {{"title", "Rain"}, {"category", "ambience"}, {"sceneId", scene}, {"shotId", shot}}), c.errorMessage());
        cue = id(c.soundCues());
        require(audio.importRecording(cue, QUrl::fromLocalFile(wave), "Original", "Self-created silence", "unknown", {}), audio.message());
        waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
        const auto candidate = c.soundCueSnapshot(cue).value("candidates").toList().first().toMap();
        audioPath = QDir(c.currentProjectPath()).filePath(candidate.value("asset").toMap().value("relativePath").toString());
        require(c.editSoundCandidate(c.soundCueSnapshot(cue), candidate.value("id").toString(), {{"status", "accepted"}}), c.errorMessage());
        require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "Rain tonight"}, {"language", "中文"},
            {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage()); line = id(c.dialogueLines());
        require(dialogue.importRecording(line, QUrl::fromLocalFile(wave), "Voice", "Self-created silence", "unknown", {}), dialogue.message());
        waitFor([&] { return !dialogue.busy(); }); require(dialogue.status() == "completed", dialogue.message());
        require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), id(c.dialogueAudioSnapshot(line).value("candidates").toList()),
            {{"shotId", shot}, {"status", "accepted"}, {"clipEndSeconds", .6}}), c.errorMessage());
    }
    QVariantMap plan() const { return c.soundMixSnapshot("中文", scene, shot); }
    QVariantMap context() const { return preview.context(plan()); }
    void start(double first = 0, double last = -1) { require(preview.start(context(), video, true, first, last), preview.message()); }
    void finish() { waitFor([&] { return !preview.busy(); }); }
};
void workflow(const QString& root)
{
    Fixture f(root); const auto baseline = f.context(), plan = f.plan();
    require(plan.value("sources").toList().size() == 2, "dialogue and ambience not mixed");
    require(!f.preview.start(baseline, f.video, false) && !f.preview.start(baseline, "other", true), "implicit/unrelated video played");
    require(!f.preview.start(baseline, f.video, true, .5, .4)
        && !f.preview.start(baseline, f.video, true, 0, 1)
        && !f.preview.start(baseline, f.video, true, std::numeric_limits<double>::quiet_NaN()), "invalid range played");
    require(f.preview.context(f.c.soundMixSnapshot("中文", f.scene)).isEmpty()
        && f.preview.context(f.c.soundMixSnapshot("中文")).isEmpty(), "scene/episode guessed actual picture mapping");
    int events = 0; bool pixels = false;
    QObject::connect(&f.preview, &media::SoundMixPreviewController::frameChanged, &f.c, [&] {
        if (f.preview.frameAvailable()) { ++events; pixels = pixels || f.preview.frames()->state().image.size() == QSize(160, 120); }
    });
    f.start(); require(f.c.audioIoBusy() && !f.c.closeProject() && !f.c.beginAudioIo(), "IO protection missing"); f.finish();
    const auto report = f.preview.report();
    require(f.preview.status() == "completed" && events > 2 && pixels, f.preview.message());
    require(report.value("playbackCompleted").toBool() && report.value("previewFrames").toInt() == 20
        && report.value("playedFrames").toInt() == 38400 && report.value("overlapMilliseconds").toInt() == 600
        && report.value("adaptiveDialoguePriority").toBool() && report.value("dialoguePeak").toDouble() >= 0
        && !report.value("extendsBeyondVideo").toBool() && report.value("silent").toBool(), "mixed audio/picture statistics wrong");
    require(f.plan() == plan && !f.c.audioIoBusy(), "preview changed plan");
    f.start(.2, .6); f.finish();
    require(f.preview.status() == "completed" && f.preview.report().value("previewFrames").toInt() == 10
        && f.preview.report().value("playedFrames").toInt() == 19200 && f.preview.positionSeconds() >= .599, "selected range mapping failed");
    f.start(); waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); });
    require(f.preview.busy(), f.preview.message()); f.preview.cancel(); f.finish();
    require(f.preview.status() == "cancelled" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "cancel kept result");
    f.start(); f.preview.cancel(); f.finish(); require(!f.c.audioIoBusy(), "prepare cancellation leaked IO");
    f.start(); f.finish(); require(f.preview.status() == "completed", f.preview.message());
    require(f.c.saveSoundCue(f.c.soundCueSnapshot(f.cue), {{"gain", .25}, {"startMilliseconds", 400}}), f.c.errorMessage());
    require(f.preview.status() == "stale" && !f.preview.frameAvailable() && f.preview.report().isEmpty()
        && !f.preview.start(baseline, f.video, true), "changed sound reused old confirmation");
    f.start(); f.finish();
    require(f.preview.status() == "completed" && f.preview.frameGap() && !f.preview.frameAvailable()
        && f.preview.report().value("extendsBeyondVideo").toBool(), "short picture froze last frame");
    f.start(1.05, 1.15); f.finish();
    require(f.preview.status() == "failed" && f.preview.message().contains("没有对应画面"), "no-picture range silently played");
    std::cout << "PASS explicit single-shot mapping, actual mixed playback, range, cancel/restart, changed gain/placement and picture gaps\n";
}
void failureIsolation(const QString& root)
{
    Fixture f(root); const auto plan = f.plan();
    for (const auto& path : {f.videoPath, f.audioPath}) {
        const auto original = read(path); auto changed = original; changed[changed.size() - 1] ^= 1;
        write(path, changed); f.start(); f.finish();
        require(f.preview.status() == "failed" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "tampered source played");
        write(path, original); bool modified = false;
        const auto connection = QObject::connect(&f.preview, &media::SoundMixPreviewController::phaseRequested, &f.c, [&](const QString& phase) {
            if (phase == "playing" && !modified) { write(path, changed); modified = true; }
        });
        f.start(); f.finish(); QObject::disconnect(connection);
        require(modified && f.preview.status() == "failed" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "end verification accepted altered source");
        write(path, original); require(f.plan() == plan, "failure changed saved candidates");
    }
    const auto originalEpisode = f.c.currentEpisodeId(); require(f.c.createEpisode("Other"), f.c.errorMessage());
    const auto otherEpisode = f.c.currentEpisodeId(); require(f.c.selectEpisode(originalEpisode), f.c.errorMessage());
    f.start(); require(f.c.selectEpisode(otherEpisode), f.c.errorMessage()); f.finish();
    require(!f.preview.frameAvailable() && f.preview.report().isEmpty() && !f.c.audioIoBusy(), "late old-episode picture published");
    require(f.c.selectEpisode(originalEpisode), f.c.errorMessage());
    { media::SoundMixPreviewController temporary(&f.c); require(temporary.start(f.context(), f.video, true), temporary.message()); }
    require(!f.c.audioIoBusy(), "destructor leaked IO");
    std::cout << "PASS audio/video source tampering before/during playback, end verification, episode/destructor isolation\n";
}
void subtitleWorkflow(const QString& root)
{
    Fixture f(root);
    const auto addLine = [&](const QString& language, const QString& shot, double start) {
        require(f.c.saveDialogueLine(f.c.newDialogueSnapshot(), {{"text", "第二句"}, {"language", language},
            {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), f.c.errorMessage());
        const auto line = f.c.dialogueLines().last().toMap().value("id").toString();
        require(f.dialogue.importRecording(line, QUrl::fromLocalFile(f.audioPath), "Voice", "Original silence", "unknown", {}), f.dialogue.message());
        waitFor([&] { return !f.dialogue.busy(); }); require(f.dialogue.status() == "completed", f.dialogue.message());
        require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(line), id(f.c.dialogueAudioSnapshot(line).value("candidates").toList()),
            {{"status", "accepted"}, {"shotId", shot}, {"placementSeconds", start}, {"clipEndSeconds", .2}}), f.c.errorMessage());
        require(f.c.createSubtitleFromDialogue(f.c.dialogueAudioSnapshot(line)), f.c.errorMessage()); return line;
    };
    require(f.c.createSubtitleFromDialogue(f.c.dialogueAudioSnapshot(f.line)), f.c.errorMessage());
    const auto second = addLine("中文", f.shot, .3), third = addLine("中文", f.shot, .55);
    addLine("English", f.shot, 0); addLine("中文", {}, 0);
    const auto tracks = f.context().value("subtitleTracks").toList();
    require(tracks.size() == 1 && f.c.subtitleTracks().size() == 3, "language/episode-zero tracks leaked into mix selection");
    const auto trackId = id(tracks);
    const auto edit = [&](int index, const QString& text, qint64 start, qint64 end) {
        const auto snapshot = f.c.subtitleTrackSnapshot(trackId);
        const auto segment = snapshot.value("track").toMap().value("segments").toList()[index].toMap();
        require(f.c.saveSubtitleSegment(snapshot, segment.value("id").toString(),
            {{"text", text}, {"startMilliseconds", start}, {"endMilliseconds", end}}, false), f.c.errorMessage());
    };
    edit(0, "<b>首句</b>\n原文", 100, 450); edit(1, "第二句", 300, 1000); edit(2, "选区外字幕", 800, 900);
    const auto baseline = f.context();
    const auto selection = f.preview.subtitleSelection(baseline, trackId);
    const auto cues = selection.value("segments").toList();
    require(selection.value("ready").toBool() && cues.size() == 2 && selection.value("outsideSegments").toInt() == 1
        && selection.value("clippedSegments").toInt() == 1 && selection.value("missingDialogueSubtitles").toInt() == 1
        && selection.value("issues").toList().size() >= 3, "subtitle range/risk accounting incorrect");
    const auto active = [&](qint64 milliseconds) { return media::activeSoundMixSubtitles(selection, milliseconds * 10000); };
    require(active(99).isEmpty() && active(100).size() == 1 && active(300).size() == 2
        && active(449).size() == 2 && active(450).size() == 1 && active(800).isEmpty(), "subtitle overlap/half-open boundaries wrong");
    const auto partial = f.preview.subtitleSelection(baseline, trackId, .200020833333, .6);
    require(media::activeSoundMixSubtitles(partial, 2000208).size() == 1
        && media::activeSoundMixSubtitles(partial, 2000207).isEmpty()
        && media::activeSoundMixSubtitles(partial, 6000000).isEmpty(), "sample-aligned selected-range boundary wrong");
    const auto moved = f.preview.subtitleSelection(baseline, trackId, .6, .7).value("segments").toList();
    require(moved.size() == 1 && moved.first().toMap().value("audioIncluded").toBool()
        && !moved.first().toMap().value("audioInRange").toBool(), "out-of-range audio was claimed played");
    require(!f.preview.start(baseline, f.video, true, 0, -1, "missing-track") && !f.c.audioIoBusy(), "unrelated subtitle track started");
    auto unresolved = baseline; auto unavailable = tracks.first().toMap(); unavailable.insert("positionUnresolved", true);
    unresolved.insert("subtitleTracks", QVariantList{unavailable});
    require(!media::soundMixSubtitleSelection(unresolved, trackId, 0, 38400).value("ready").toBool()
        && !f.preview.start(unresolved, f.video, true, 0, -1, trackId), "unresolved/forged track started");
    QSet<QString> observed; bool overlap = false;
    const auto connection = QObject::connect(&f.preview, &media::SoundMixPreviewController::frameChanged, &f.c, [&] {
        const auto current = f.preview.activeSubtitles(); overlap = overlap || current.size() == 2;
        for (const auto& value : current) observed.insert(value.toMap().value("id").toString());
    });
    require(f.preview.start(baseline, f.video, true, 0, -1, trackId), f.preview.message()); f.finish(); QObject::disconnect(connection);
    require(f.preview.status() == "completed" && overlap && observed.size() == 2 && f.preview.activeSubtitles().isEmpty(), f.preview.message());
    require(f.preview.report().value("subtitles").toMap() == selection && f.context() == baseline, "subtitle report lost exact revision or changed source");
    f.start(); f.finish();
    require(!f.preview.report().value("subtitles").toMap().value("selected").toBool(), "subtitles implicitly persisted into new preview");
    require(f.preview.start(f.context(), f.video, true, 0, -1, trackId), f.preview.message());
    waitFor([&] { return !f.preview.activeSubtitles().isEmpty() || !f.preview.busy(); });
    require(f.preview.busy(), f.preview.message()); f.preview.cancel();
    require(f.preview.activeSubtitles().isEmpty(), "cancel kept live subtitles"); f.finish();
    require(f.preview.report().isEmpty(), "cancel claimed completed subtitle playback");
    edit(0, "修改后的字幕", 100, 450);
    require(f.preview.status() == "stale" && !f.preview.start(baseline, f.video, true, 0, -1, trackId), "subtitle edit reused old preview confirmation");
    const auto firstCandidate = id(f.c.dialogueAudioSnapshot(f.line).value("candidates").toList());
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), firstCandidate,
        {{"mixSettings", QVariantMap{{"gain", 1.0}, {"muted", true}}}}), f.c.errorMessage());
    auto warningCue = f.preview.subtitleSelection(f.context(), trackId).value("segments").toList().first().toMap();
    require(!warningCue.value("audioIncluded").toBool() && warningCue.value("warning").toString().contains("未混入"), "muted dialogue claimed in mix");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), firstCandidate, {{"status", "candidate"}}), f.c.errorMessage());
    warningCue = f.preview.subtitleSelection(f.context(), trackId).value("segments").toList().first().toMap();
    require(!warningCue.value("audioIncluded").toBool(), "unaccepted recording claimed in mix");
    require(f.c.removeDialogueLine(f.c.dialogueLineSnapshot(f.line)), f.c.errorMessage());
    warningCue = f.preview.subtitleSelection(f.context(), trackId).value("segments").toList().first().toMap();
    require(!warningCue.value("audioIncluded").toBool() && !warningCue.value("warning").toString().isEmpty(), "orphan subtitle silently dropped");
    require(f.preview.start(f.context(), f.video, true, .2, .6, trackId), f.preview.message()); f.finish();
    require(f.preview.status() == "completed" && f.preview.report().value("subtitles").toMap().value("segments").toList().size() == 2,
        "warned subtitle comparison unavailable");
    std::cout << "PASS formal track selection, multi-cue/overlap clock, scope/revision, cancellation, muted/orphan/range warnings\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir directory;
    QCoreApplication::setOrganizationName("SceneForgeMixPreviewTests"); QCoreApplication::setApplicationName("MixPreviewTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.filePath("system"));
    const auto caches = [] { return QDir(QDir::tempPath()).entryList({"sceneforge-video-preview-*.cache", "sceneforge-mix-*", "sceneforge-media-check-*"}, QDir::Files | QDir::Dirs | QDir::NoDotAndDotDot); };
    try {
        require(directory.isValid(), "temporary directory"); const auto before = caches();
        workflow(directory.filePath("workflow")); failureIsolation(directory.filePath("failure")); subtitleWorkflow(directory.filePath("subtitles"));
        require(caches() == before, "temporary picture/mix/source cache leaked");
    } catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
    return 0;
}
