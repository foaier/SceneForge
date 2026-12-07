#include "../src/media/dialoguepreviewcontroller.h"
#include "../src/media/dialoguemediacheckcontroller.h"
#include "../src/media/dialogueaudiocontroller.h"
#include "../src/project/projectcontroller.h"
#include "videofixture.h"
#include "wavefixture.h"
#include "highresolutionwavefixture.h"
#include "mp3fixture.h"
#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QSettings>
#include <QTemporaryDir>
#include <QTimer>
#include <iostream>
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
QString id(const QVariantList& list) { return list.first().toMap().value("id").toString(); }
QByteArray read(const QString& path) { QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes) { QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), "write fixture"); }
struct Fixture {
    project::ProjectController c;
    media::DialogueAudioController audio{&c};
    media::DialogueMediaCheckController check{&c};
    media::DialoguePreviewController preview{&c};
    QString line, candidate, video, subtitle, shot, storedSubtitle;
    QByteArray subtitleBytes;
    explicit Fixture(const QString& root) {
        QDir().mkpath(root); QString error;
        const auto movie = QDir(root).filePath("picture.mp4"), wave = QDir(root).filePath("voice.wav"), sub = QDir(root).filePath("words.srt");
        subtitleBytes = QStringLiteral("1\n00:00:00,000 --> 00:00:00,800\n天亮后见。\n").toUtf8(); write(sub, subtitleBytes);
        require(writeVideoFixture(movie, &error) && writeSilentWave(wave), error);
        require(c.setLibraryRoot(QDir(root).filePath("library")) && c.createProject("Preview", {}, "series") && c.createScene(), c.errorMessage());
        require(c.createShot(id(c.scenes())), c.errorMessage()); shot = id(c.shots());
        require(c.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(movie), "video_reference")
            && c.importShotMediaAsset(shot, "subtitle", QUrl::fromLocalFile(sub), "subtitle_reference"), c.errorMessage());
        for (const auto& item : c.mediaAssets()) {
            const auto asset = item.toMap();
            if (asset.value("mediaType") == "video") video = asset.value("id").toString();
            if (asset.value("mediaType") == "subtitle") { subtitle = asset.value("id").toString(); storedSubtitle = QDir(c.currentProjectPath()).filePath(asset.value("relativePath").toString()); }
        }
        require(c.saveDialogueLine(c.newDialogueSnapshot(), {{"text", "天亮后见。"}, {"language", "中文"},
            {"speakerKind", "narration"}, {"characterId", ""}, {"delivery", QVariantMap{}}}), c.errorMessage()); line = id(c.dialogueLines());
        require(audio.importRecording(line, QUrl::fromLocalFile(wave), "Original", "Self-created silence", "unknown", {}), audio.message());
        waitFor([&] { return !audio.busy(); }); require(audio.status() == "completed", audio.message());
        candidate = id(c.dialogueAudioSnapshot(line).value("candidates").toList());
        require(c.editDialogueAudio(c.dialogueAudioSnapshot(line), candidate, {{"shotId", shot}, {"status", "accepted"}}), c.errorMessage());
    }
    void link(bool subtitles = true) {
        require(check.start(line, candidate, video, subtitles ? subtitle : QString{}, subtitles), check.message()); waitFor([&] { return !check.busy(); });
        require(!check.report().isEmpty(), check.message()); if (subtitles) require(check.compareSubtitle(1, true), "compare subtitle");
        require(check.saveSelection(true), check.message()); waitFor([&] { return !check.busy(); });
        require(c.dialogueMediaLinkStatus(line, candidate).value("status") == "linked", check.message());
    }
    void start() { require(preview.start(line, candidate, true), preview.message()); }
};
void workflow(const QString& root)
{
    Fixture f(root);
    require(!f.preview.start(f.line, f.candidate, true), "unconfirmed relation played"); f.link();
    const auto before = f.c.dialogueAudioSnapshot(f.line);
    require(!f.preview.start(f.line, f.candidate, false), "implicit playback");
    int frameEvents = 0; bool pixels = false; double maximumPosition = 0;
    QObject::connect(&f.preview, &media::DialoguePreviewController::frameChanged, &f.c, [&] {
        if (!f.preview.frameAvailable()) return;
        ++frameEvents; const auto state = f.preview.frames()->state();
        pixels = pixels || state.image.size() == QSize(160, 120);
        maximumPosition = std::max(maximumPosition, f.preview.positionSeconds());
    });
    f.start(); require(f.c.audioIoBusy() && !f.c.closeProject() && !f.c.beginAudioIo(), "IO/close protection missing");
    waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && frameEvents > 2 && pixels && maximumPosition >= .75, f.preview.message());
    require(f.preview.report().value("previewFrames").toInt() == 20 && f.preview.report().value("playedFrames").toInt() >= 12000
        && f.preview.report().value("comparison").toMap().value("cue").toMap().value("text") == "天亮后见。", "video interval/subtitle/device clock missing");
    require(f.c.dialogueAudioSnapshot(f.line) == before && read(f.storedSubtitle) == f.subtitleBytes && !f.c.audioIoBusy(), "preview changed source/confirmation");
    f.start(); waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); });
    require(f.preview.busy(), f.preview.message()); f.preview.cancel(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "cancelled" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "stop retained completed result");
    f.start(); f.preview.cancel(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "cancelled" && !f.c.audioIoBusy(), "prepare cancellation failed");
    f.start(); waitFor([&] { return !f.preview.busy(); }); require(f.preview.status() == "completed", f.preview.message());
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"placementSeconds", .6}, {"clipStartSeconds", .1}, {"clipEndSeconds", .5}}), f.c.errorMessage());
    require(!f.preview.frameAvailable() && f.preview.report().isEmpty() && !f.preview.start(f.line, f.candidate, true), "stale relation reused");
    f.link(); f.start(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report().value("previewFrames").toInt() == 10 && f.preview.positionSeconds() >= .95, f.preview.message());
    const auto firstCandidate = f.candidate;
    const auto mp3 = root + "/stereo.mp3"; require(writeSilentMp3(mp3), "MP3 fixture");
    require(f.audio.importRecording(f.line, QUrl::fromLocalFile(mp3), "MP3 candidate", "Original silence", "unknown", {}), f.audio.message());
    waitFor([&] { return !f.audio.busy(); }); require(f.audio.status() == "completed", f.audio.message());
    f.candidate = f.c.dialogueAudioSnapshot(f.line).value("candidates").toList().last().toMap().value("id").toString();
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate,
        {{"shotId", f.shot}, {"clipStartSeconds", .1}, {"clipEndSeconds", .6}, {"placementSeconds", .2}}), f.c.errorMessage());
    f.link(false); f.start(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.positionSeconds() >= .69
        && f.preview.report().value("previewFrames").toInt() == 13, "MP3/stereo adjusted preview: " + f.preview.message());
    const auto candidates = f.c.dialogueAudioSnapshot(f.line).value("candidates").toList();
    require(candidates.first().toMap().value("id") == firstCandidate && candidates.first().toMap().value("status") == "accepted"
        && candidates.last().toMap().value("status") == "candidate", "preview implicitly changed adopted recording");
    const auto floating = root + "/float32.wav";
    require(writeWaveFixture(floating, highResolutionWave(QByteArray(38400 * 4, '\0'), 32, true, true)), "float fixture");
    require(f.audio.importRecording(f.line, QUrl::fromLocalFile(floating), "Float candidate", "Original silence", "unknown", {}), f.audio.message());
    waitFor([&] { return !f.audio.busy(); }); require(f.audio.status() == "completed", f.audio.message());
    f.candidate = f.c.dialogueAudioSnapshot(f.line).value("candidates").toList().last().toMap().value("id").toString();
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"shotId", f.shot}, {"clipStartSeconds", .1}, {"clipEndSeconds", .6}}), f.c.errorMessage());
    f.link(false); f.start(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report().value("playedFrames").toInt() >= 23000
        && f.preview.message().contains("16 位") && f.preview.report().value("playbackWarning").toString().contains("16 位"),
        "float audio picture clock or warning: " + f.preview.message());
    std::cout << "PASS confirmed actual pixels/audio clock, full playback, source preservation, stop/restart, adjusted PCM and stereo MP3 candidates\n";
}
void formalSubtitles(const QString& root)
{
    Fixture f(root);
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate,
        {{"clipStartSeconds", .1}, {"clipEndSeconds", .6}, {"placementSeconds", .2}}), f.c.errorMessage());
    require(f.c.createSubtitleFromDialogue(f.c.dialogueAudioSnapshot(f.line)), f.c.errorMessage());
    const auto track = id(f.c.subtitleTracks());
    const auto segment = id(f.c.subtitleTracks().first().toMap().value("segments").toList());
    const auto context = [&] { return f.preview.subtitleContext(track, segment); };
    const auto edit = [&](const QString& text, int start, int end) {
        require(f.c.saveSubtitleSegment(f.c.subtitleTrackSnapshot(track), segment,
            {{"text", text}, {"startMilliseconds", start}, {"endMilliseconds", end}}), f.c.errorMessage());
    };
    const auto initial = context();
    require(!f.preview.startSubtitle(initial, f.video, false) && !f.preview.startSubtitle(initial, "unknown-video", true),
        "implicit/foreign-video subtitle preview started");
    auto forged = initial; auto formal = forged.value("formalSubtitle").toMap();
    auto cue = formal.value("cue").toMap(); cue.insert("text", "Forged"); formal.insert("cue", cue); forged.insert("formalSubtitle", formal);
    require(!f.preview.startSubtitle(forged, f.video, true), "caller modified subtitle snapshot accepted");
    edit(QStringLiteral("天亮之后见。"), 250, 1200);
    require(!f.preview.startSubtitle(initial, f.video, true), "old subtitle revision accepted");
    const auto saved = f.c.subtitleTrackSnapshot(track), audio = f.c.dialogueAudioSnapshot(f.line);
    const auto linkBefore = f.c.dialogueMediaLinkStatus(f.line, f.candidate);
    require(f.preview.startSubtitle(context(), f.video, true), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    const auto report = f.preview.report(), comparison = report.value("comparison").toMap();
    const auto selected = report.value("formalSubtitle").toMap();
    require(f.preview.status() == "completed" && report.value("previewFrames").toInt() == 13
        && f.preview.positionSeconds() >= .69, f.preview.message());
    require(selected.value("trackId") == track && selected.value("cue").toMap().value("id") == segment
        && selected.value("trackRevisionId") == saved.value("track").toMap().value("revisionId")
        && comparison.value("cue").toMap().value("text") == "天亮之后见。", "formal revision/text missing");
    QStringList rules;
    for (const auto& item : comparison.value("findings").toList()) rules.append(item.toMap().value("rule").toString());
    require(rules.contains("subtitle_text") && rules.contains("subtitle_coverage") && rules.contains("subtitle_outside_video")
        && comparison.value("startOffsetMilliseconds").toDouble() == 50, "actual subtitle timing findings missing");
    require(f.c.subtitleTrackSnapshot(track) == saved && f.c.dialogueAudioSnapshot(f.line) == audio
        && f.c.dialogueMediaLinkStatus(f.line, f.candidate) == linkBefore && read(f.storedSubtitle) == f.subtitleBytes,
        "formal playback changed draft, confirmation or file association");
    edit(QStringLiteral("第二次修订"), 300, 650);
    require(f.preview.status() == "stale" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "edited subtitle retained old preview");
    const auto latest = context();
    require(f.preview.startSubtitle(latest, f.video, true), f.preview.message());
    waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); });
    require(f.preview.busy(), f.preview.message()); f.preview.cancel(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "cancelled" && f.preview.report().isEmpty(), "formal cancellation retained report");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"placementSeconds", .3}}), f.c.errorMessage());
    require(!f.preview.startSubtitle(latest, f.video, true), "changed recording accepted from old formal context");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"status", "rejected"}}), f.c.errorMessage());
    require(!context().value("subtitleError").toString().isEmpty() && !f.preview.startSubtitle(context(), f.video, true), "unadopted recording played as adopted subtitle");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"status", "accepted"}, {"shotId", ""}}), f.c.errorMessage());
    require(!f.preview.startSubtitle(context(), f.video, true), "changed coordinate played");
    require(f.c.createSubtitleFromDialogue(f.c.dialogueAudioSnapshot(f.line)), f.c.errorMessage());
    const auto episodeTrack = f.c.subtitleTracks().last().toMap();
    const auto episodeContext = f.preview.subtitleContext(episodeTrack.value("id").toString(), id(episodeTrack.value("segments").toList()));
    require(episodeContext.value("subtitleError").toString().contains("本集零点")
        && !f.preview.startSubtitle(episodeContext, f.video, true), "episode zero treated as shot zero");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"shotId", f.shot}}), f.c.errorMessage());
    const auto projectPath = f.c.currentProjectPath(); require(f.c.closeProject() && f.c.openProject(projectPath), f.c.errorMessage());
    require(f.preview.startSubtitle(context(), f.video, true), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed", f.preview.message());
    const auto firstEpisode = f.c.currentEpisodeId(); require(f.c.createEpisode("Other"), f.c.errorMessage()); const auto other = f.c.currentEpisodeId();
    require(f.c.selectEpisode(firstEpisode), f.c.errorMessage());
    require(f.preview.startSubtitle(context(), f.video, true), f.preview.message());
    require(f.c.selectEpisode(other), f.c.errorMessage()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.report().isEmpty() && !f.preview.frameAvailable() && !f.c.audioIoBusy(), "old formal episode published preview");
    require(f.c.selectEpisode(firstEpisode), f.c.errorMessage());
    QString videoPath;
    for (const auto& item : f.c.mediaAssets()) if (item.toMap().value("id") == f.video)
        videoPath = QDir(f.c.currentProjectPath()).filePath(item.toMap().value("relativePath").toString());
    const auto videoBytes = read(videoPath); auto changed = videoBytes; changed[changed.size() - 1] ^= 1;
    bool modified = false;
    const auto connection = QObject::connect(&f.preview, &media::DialoguePreviewController::phaseRequested, &f.c, [&](const QString& phase) {
        if (phase == "playing" && !modified) { write(videoPath, changed); modified = true; }
    });
    require(f.preview.startSubtitle(context(), f.video, true), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    QObject::disconnect(connection); write(videoPath, videoBytes);
    require(modified && f.preview.status() == "failed" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "formal source verification failed");
    const auto baseReport = QVariantMap{{"text", "same"}, {"audioStartTicks", 2000000}, {"audioEndTicks", 7000000}, {"videoDurationTicks", 10000000}};
    const auto testCue = QVariantMap{{"id", "selected"}, {"text", "same"}, {"startMilliseconds", 1100}, {"endMilliseconds", 1400}};
    const auto tested = media::compareSubtitleTiming(baseReport, testCue,
        {QVariantMap{{"id", "other"}, {"startMilliseconds", 1200}, {"endMilliseconds", 1500}}});
    rules.clear(); for (const auto& item : tested.value("findings").toList()) rules.append(item.toMap().value("rule").toString());
    require(rules.contains("subtitle_no_overlap") && rules.contains("subtitle_overlap") && rules.contains("subtitle_outside_video"),
        "stable-identity peer or no-overlap checks lost");
    std::cout << "PASS formal subtitle revisions, actual playback, findings, stale/foreign context, cancellation, reopen, coordinates and source verification\n";
}
void failures(const QString& root)
{
    Fixture f(root); f.link(); const auto original = f.c.dialogueAudioSnapshot(f.line);
    auto changed = f.subtitleBytes; changed[changed.size() - 2] ^= 1; write(f.storedSubtitle, changed);
    f.start(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "failed" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "changed source played"); write(f.storedSubtitle, f.subtitleBytes);
    bool modified = false;
    const auto connection = QObject::connect(&f.preview, &media::DialoguePreviewController::phaseRequested, &f.c, [&](const QString& phase) {
        if (phase == "playing" && !modified) { write(f.storedSubtitle, changed); modified = true; }
    });
    f.start(); waitFor([&] { return !f.preview.busy(); }); QObject::disconnect(connection);
    require(modified && f.preview.status() == "failed" && f.preview.report().isEmpty() && !f.preview.frameAvailable(), "end source verification failed to invalidate preview");
    write(f.storedSubtitle, f.subtitleBytes); require(f.c.dialogueAudioSnapshot(f.line) == original, "failure changed original candidate");
    const auto firstEpisode = f.c.currentEpisodeId(); require(f.c.createEpisode("Other"), f.c.errorMessage()); const auto other = f.c.currentEpisodeId();
    require(f.c.selectEpisode(firstEpisode), f.c.errorMessage()); f.start();
    require(f.c.selectEpisode(other), f.c.errorMessage()); waitFor([&] { return !f.preview.busy(); });
    require(!f.preview.frameAvailable() && f.preview.report().isEmpty() && !f.c.audioIoBusy(), "old episode published frames");
    require(f.c.selectEpisode(firstEpisode), f.c.errorMessage());
    { media::DialoguePreviewController temporary(&f.c); require(temporary.start(f.line, f.candidate, true), temporary.message()); }
    require(!f.c.audioIoBusy(), "destructor leaked IO");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"placementSeconds", .8}}), f.c.errorMessage());
    f.link(false); f.start(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.frameGap() && !f.preview.frameAvailable(), "outside video replayed last picture instead of gap");
    require(f.c.editDialogueAudio(f.c.dialogueAudioSnapshot(f.line), f.candidate, {{"placementSeconds", 1.2}}), f.c.errorMessage());
    f.link(false); f.start(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "failed" && f.preview.message().contains("没有对应"), "no-picture range played as verified picture");
    std::cout << "PASS before/during-play source tampering, episode/destructor isolation, partial/no-picture ranges\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir directory;
    QCoreApplication::setOrganizationName("SceneForgePreviewTests"); QCoreApplication::setApplicationName("PreviewTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.filePath("settings"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, directory.filePath("system"));
    const auto caches = [] { return QDir(QDir::tempPath()).entryList({"sceneforge-video-preview-*.cache"}, QDir::Files); };
    try {
        require(directory.isValid(), "temporary directory"); const auto before = caches();
        workflow(directory.filePath("workflow")); failures(directory.filePath("failures")); formalSubtitles(directory.filePath("formal"));
        require(caches() == before, "preview cache leaked");
    } catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
    return 0;
}
