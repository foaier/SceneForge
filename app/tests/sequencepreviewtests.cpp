#include "../src/media/sequencepreviewcontroller.h"
#include "../src/media/sequencesourcecontroller.h"
#include "../src/media/sequencepicturesnapshot.h"
#include "../src/project/projectcontroller.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QColorSpace>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
void waitFor(const std::function<bool()>& predicate)
{
    QElapsedTimer timer; timer.start();
    while (!predicate() && timer.elapsed() < 60000) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); }
    require(predicate(), "asynchronous timeout");
}
void events(int milliseconds)
{ QElapsedTimer timer; timer.start(); while (timer.elapsed() < milliseconds) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); } }
QByteArray bytes(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
struct Fixture {
    QTemporaryDir root;
    ProjectController projects;
    SequenceSourceController sources;
    SequencePreviewController preview;
    QString version, red, blue, wave;
    Fixture(const SequencePreviewWorkers& workers, const QString& encoder) : sources(&projects, nullptr, workers.probe), preview(&projects, nullptr, workers)
    {
        require(projects.setLibraryRoot(root.filePath("library")) && projects.createProject("Preview", {}, "series"), projects.errorMessage());
        version = projects.createEditSequence(projects.editSequenceSnapshot(), "Two shots", "中文", 25, 1, 1920, 1080);
        require(!version.isEmpty(), projects.errorMessage());
        require(projects.createScene(), projects.errorMessage());
        for (const auto& color : {QStringLiteral("red"), QStringLiteral("blue")}) {
            const auto file = root.filePath(color + ".mp4"); QProcess process;
            process.start(encoder, {"-v", "error", "-f", "lavfi", "-i", "color=c=" + color + ":s=160x90:r=25:d=1",
                "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
                "-c:v", "libopenh264", "-colorspace", "bt709", "-color_primaries", "bt709", "-color_trc", "bt709",
                "-color_range", "tv", "-chroma_sample_location", "left", file});
            require(process.waitForFinished(30000) && process.exitCode() == 0, QString::fromUtf8(process.readAllStandardError()));
            require(projects.createShot(projects.scenes()[0].toMap()["id"].toString()), projects.errorMessage());
            const auto shot = projects.shots().last().toMap()["id"].toString();
            require(projects.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(file), "picture"), projects.errorMessage());
            const auto choices = sources.choices(baseline(), "video");
            require(sources.add(baseline(), track("video"), choices.last().toMap()["key"].toString(), 0, color == "red" ? 0 : 30), sources.message());
            waitFor([&] { return !sources.busy(); }); require(sources.status() == "completed", sources.message());
            if (color == "red") red = file; else blue = file;
        }
        wave = root.filePath("silence.wav"); require(writeSilentWave(wave, 2800), "wave");
        require(projects.importShotMediaAsset(projects.shots()[0].toMap()["id"].toString(), "audio", QUrl::fromLocalFile(wave), "audio_other"), projects.errorMessage());
        require(sources.add(baseline(), track("audio"), sources.choices(baseline(), "audio")[0].toMap()["key"].toString(), 0, 0), sources.message());
        waitFor([&] { return !sources.busy(); }); require(sources.status() == "completed", sources.message());
    }
    QVariantMap baseline() { return projects.editSequenceSnapshot(version); }
    QString track(const QString& type) { return baseline()["sequence"].toMap()[type + "Tracks"].toList()[0].toMap()["id"].toString(); }
};
void plans(Fixture& f)
{
    auto plan = f.preview.plan(f.baseline(), 0, -1, 320);
    require(plan["ready"].toBool() && plan["width"] == 320 && plan["height"] == 180
        && plan["endFrame"] == 70 && plan["endSample"] == 134400, "plan frame/sample/extent mismatch");
    for (const auto& range : QList<QPair<double, double>>{{-1, 3}, {0, 71}, {1, 1}, {.1, 2}, {0, -2}})
        require(!f.preview.plan(f.baseline(), range.first, range.second, 320)["ready"].toBool(), "invalid range accepted");
    require(!f.preview.plan(f.baseline(), 0, 2, 500)["ready"].toBool(), "unknown extent accepted");
    ProjectInfo info; ProjectDraft draft; QString error;
    require(f.projects.captureEditSequence(f.baseline(), &info, &draft, &error), error);
    SequencePreviewPlan result;
    auto sequence = draft.editSequences[0]; --sequence.audioTracks[0].clips[0].sourceOut;
    require(makeSequencePreviewPlan(sequence, 0, -1, 320, &result, &error) && result.endFrame == 70 && result.endSample == 134397,
        "partial final frame extended actual sound range");
    sequence = draft.editSequences[0]; sequence.audioTracks[0].clips[0].startSample = 48000LL * 3600;
    require(!makeSequencePreviewPlan(sequence, 0, -1, 320, &result, &error) && error.contains("2 GiB"), "preview budget not enforced");
    sequence = draft.editSequences[0]; sequence.width = 1080; sequence.height = 1920;
    require(makeSequencePreviewPlan(sequence, 0, -1, 320, &result, &error) && result.displaySize == QSize(180, 320), "portrait preview changed aspect");
    sequence.width = 1080; sequence.height = 1080;
    require(makeSequencePreviewPlan(sequence, 0, -1, 640, &result, &error) && result.displaySize == QSize(640, 640), "square preview changed aspect");
    sequence.width = 1920; sequence.height = 1080; sequence.frameRate = {30000, 1001};
    for (auto& track : sequence.videoTracks) for (auto& clip : track.clips) clip.sourceRate = sequence.frameRate;
    require(makeSequencePreviewPlan(sequence, 7, 17, 320, &result, &error), error);
    require(result.firstSample == 11211 && result.endSample == 27227, "fractional boundaries drifted");
}
void actualPlayback(Fixture& f)
{
    const auto saved = f.baseline(); const auto red = bytes(f.red), blue = bytes(f.blue), wave = bytes(f.wave);
    bool sawRed = false, sawBlue = false, sawGap = false, sawTail = false; qint64 last = -1;
    const auto connection = QObject::connect(&f.preview, &SequencePreviewController::frameChanged, [&] {
        if (f.preview.status() != "playing" || !f.preview.frameAvailable()) return;
        const auto frame = f.preview.frames()->state(); const auto sample = frame.positionTicks * 48000 / 10000000;
        require(sample >= last, "device position moved backward"); last = sample;
        require(frame.image.size() == QSize(320, 180) && frame.image.colorSpace() == QColorSpace(QColorSpace::SRgb), "preview extent/color changed");
        const auto color = frame.image.pixelColor(160, 90); const auto seconds = frame.positionTicks / 10000000.0;
        if (seconds > .2 && seconds < .8) { require(color.red() > 200 && color.blue() < 20, "wrong first shot"); sawRed = true; }
        if (seconds > 1.25 && seconds < 2.0) { require(color.blue() > 200 && color.red() < 20, "wrong second shot"); sawBlue = true; }
        if ((seconds > 1.04 && seconds < 1.15) || (seconds > 2.3 && seconds < 2.6)) {
            require(color.red() < 2 && color.green() < 2 && color.blue() < 2, "gap/tail not black");
            if (seconds < 1.2) sawGap = true; else sawTail = true;
        }
    });
    require(f.preview.start(saved, 0, -1, 320), f.preview.message());
    waitFor([&] { return !f.preview.busy(); }); QObject::disconnect(connection);
    require(f.preview.status() == "completed", f.preview.message());
    require(sawRed && sawBlue && sawGap && sawTail, "did not observe real shots/gap/audio tail");
    require(f.preview.report()["playedSamples"] == 134400 && f.preview.report()["playbackCompleted"].toBool()
        && f.preview.report()["peak"].toDouble() == 0, "actual device playback report wrong");
    require(f.baseline() == saved && bytes(f.red) == red && bytes(f.blue) == blue && bytes(f.wave) == wave, "preview changed saved state/originals");
    std::cout << "Device playback: " << f.preview.report()["publishedVideoFrames"].toLongLong() << " published, "
        << f.preview.report()["skippedVideoFrames"].toLongLong() << " frames skipped by device-position callbacks.\n";
}
void persistentPictures(Fixture& f, const SequencePreviewWorkers& workers)
{
    ProjectInfo info; ProjectDraft draft; QString error; std::atomic_bool cancelled{false};
    const auto prepareSession = [&] {
        require(f.projects.captureEditSequence(f.baseline(), &info, &draft, &error), error);
        auto session = std::make_shared<SequenceMediaSession>();
        require(session->prepare(info, draft, f.version, workers.probe, cancelled, &error), error); return session;
    };
    auto session = prepareSession();
    SequencePictureCacheOptions options; options.root = f.root.filePath("preview-cache");
    options.rendererDigest = sequenceRendererDigest(workers.picture, cancelled); require(options.rendererDigest.size() == 32, "actual renderer fingerprint");
    SequencePictureSnapshot original;
    require(original.prepare(workers.picture, session, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {160, 90}), error);
    SequenceVideoFrame expected; require(original.readFrame(4, cancelled, &expected, &error), error);
    SequencePictureSnapshot first;
    require(first.prepare(workers.picture, session, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {160, 90}, options), error);
    require(first.cacheState() == "stored", "first actual cache not stored");
    const auto projectPath = f.projects.currentProjectPath();
    require(f.projects.closeProject() && f.projects.openProject(projectPath), f.projects.errorMessage());
    auto reopened = prepareSession(); SequencePictureSnapshot second;
    require(second.prepare(workers.picture, reopened, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {160, 90}, options), error);
    require(second.cacheState() == "hit", "reopen/temp path change missed cache");
    SequenceVideoFrame actual; require(second.readFrame(4, cancelled, &actual, &error) && actual.rgba64 == expected.rgba64, "cached frame differs original render");
    auto entries = QDir(options.root).entryList({"*.sgpreview"}, QDir::Files); require(entries.size() == 1, "cache entry count");
    QFile corrupt(QDir(options.root).filePath(entries[0]));
    require(corrupt.open(QIODevice::ReadWrite) && corrupt.seek(corrupt.size() - 1) && corrupt.write("x", 1) == 1, "corrupt cache"); corrupt.close();
    SequencePictureSnapshot repaired;
    require(repaired.prepare(workers.picture, reopened, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {160, 90}, options), error);
    require(repaired.cacheState() == "rebuilt" && repaired.readFrame(4, cancelled, &actual, &error) && actual.rgba64 == expected.rgba64,
        "damaged persistent frame did not recover from original");
    SequencePictureSnapshot bypass;
    require(bypass.prepare(workers.picture, reopened, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {160, 90}), error);
    require(bypass.cacheState() == "disabled" && bypass.readFrame(4, cancelled, &actual, &error) && actual.rgba64 == expected.rgba64,
        "original render mode reused cache");
    SequencePictureSnapshot differentSize;
    require(differentSize.prepare(workers.picture, reopened, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {320, 180}, options), error);
    require(differentSize.cacheState() == "stored", "changed display size reused old cache");
    const auto saved = f.baseline(); require(f.projects.renameEditSequence(saved, "Cache revision"), f.projects.errorMessage());
    auto changed = prepareSession(); SequencePictureSnapshot changedPicture;
    require(changedPicture.prepare(workers.picture, changed, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {160, 90}, options), error);
    require(changedPicture.cacheState() == "stored", "changed sequence revision reused cache");
    const auto asset = draft.mediaAssets[0]; const auto assetPath = QDir(info.path).filePath(asset.relativePath);
    const auto preserved = bytes(assetPath); QFile source(assetPath);
    require(source.open(QIODevice::ReadWrite) && source.seek(source.size() - 1) && source.write("x", 1) == 1, "mutate original"); source.close();
    SequencePictureSnapshot stale;
    require(!stale.prepare(workers.picture, changed, 0, 8, cancelled, &error, 180000, maximumSequencePictureBytes, {160, 90}, options)
        && stale.path().isEmpty(), "cached image bypassed changed original");
    require(source.open(QIODevice::WriteOnly | QIODevice::Truncate) && source.write(preserved) == preserved.size(), "restore source"); source.close();
    require(clearSequencePictureCache(options.root, &error), error);
    require(QDir(options.root).entryList({"*.sgpreview"}, QDir::Files).isEmpty() && bytes(assetPath) == preserved, "clear cache changed originals");
    std::cout << "Actual persistent pictures: reopen hit, byte-equal original mode, corrupt recovery, size/revision invalidation and source verification passed.\n";
}
void actualSubtitles(Fixture& f)
{
    const auto newId=[] { return QUuid::createUuid().toString(QUuid::WithoutBraces); };
    const auto projectPath=f.projects.currentProjectPath();
    require(f.projects.closeProject(),f.projects.errorMessage());
    project::ProjectRepository repository; ProjectInfo info; ProjectDraft draft; QString error;
    require(repository.setLibraryRoot(QFileInfo(projectPath).absolutePath(),&error)
        && repository.openProject(projectPath,&info,&error) && repository.loadDraft(&draft,&error),error);
    SubtitleTrackDraft track; track.id=newId(); track.revisionId=newId(); track.episodeId=draft.editSequences[0].episodeId; track.language="中文";
    for(const auto& range : QList<QPair<qint64,qint64>>{{0,700},{1200,1900},{1500,2100}}) {
        SubtitleSegmentDraft segment; segment.id=newId(); segment.revisionId=newId(); segment.dialogueId=newId(); segment.candidateId=newId();
        segment.text=QString("字幕 %1").arg(track.segments.size()+1); segment.startMilliseconds=range.first; segment.endMilliseconds=range.second;
        track.segments.append(segment);
    }
    // 此夹具专门验证实际帧/设备时钟下的显示；缺失的录音关联必须继续报告风险。
    draft.subtitleTracks.append(track); require(repository.saveDraft(draft,&error),error); repository.closeProject();
    require(f.projects.openProject(projectPath),f.projects.errorMessage());
    require(f.projects.bindEditSequenceSubtitles(f.baseline(),{},track.id,0,2100,0),f.projects.errorMessage());
    const auto plan=f.preview.plan(f.baseline(),0,-1,320);
    require(plan["subtitles"].toMap()["segments"].toList().size()==3 && !plan["subtitles"].toMap()["issues"].toList().isEmpty(),"missing voice relation risks hidden");
    bool first=false,second=false,overlap=false,gap=false,tail=false;
    const auto connection=QObject::connect(&f.preview,&SequencePreviewController::frameChanged,[&] {
        if(f.preview.status()!="playing" || !f.preview.frameAvailable())return;
        const auto seconds=f.preview.positionSeconds(); const auto active=f.preview.activeSubtitles();
        if(seconds>.15 && seconds<.6) { require(active.size()==1 && active[0].toMap()["text"]=="字幕 1","first shot subtitle mismatch"); first=true; }
        if(seconds>.8 && seconds<1.15) { require(active.empty(),"subtitle did not clear in gap"); gap=true; }
        if(seconds>1.25 && seconds<1.45) { require(active.size()==1 && active[0].toMap()["text"]=="字幕 2","second shot subtitle mismatch"); second=true; }
        if(seconds>1.55 && seconds<1.8) { require(active.size()==2,"overlapping subtitles lost"); overlap=true; }
        if(seconds>2.2 && seconds<2.6) { require(active.empty(),"subtitle remained in audio tail"); tail=true; }
    });
    require(f.preview.start(f.baseline(),0,-1,320),f.preview.message());waitFor([&]{return !f.preview.busy();});QObject::disconnect(connection);
    require(f.preview.status()=="completed" && first && second && overlap && gap && tail && f.preview.activeSubtitles().empty(),f.preview.message());
    const auto binding=f.baseline()["sequence"].toMap()["subtitleBindings"].toList()[0].toMap()["id"].toString();
    require(f.projects.removeEditSequenceSubtitleBinding(f.baseline(),binding,true),f.projects.errorMessage());
    require(f.preview.activeSubtitles().empty() && f.preview.report().empty(),"removed binding retained old completed subtitles");
    std::cout<<"Actual two-shot device playback displayed sequential/overlapping subtitles and cleared gaps/tail.\n";
}
void controls(Fixture& f, SequencePreviewWorkers workers)
{
    require(f.preview.start(f.baseline(), 5, 45, 320), f.preview.message());
    waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); });
    require(f.preview.status() == "playing", f.preview.message()); f.preview.pause(true); events(120);
    const auto position = f.preview.positionSeconds(); events(120);
    require(f.preview.status() == "paused" && f.preview.positionSeconds() == position, "paused device clock advanced");
    f.preview.pause(false); require(f.preview.status() == "playing", "resume");
    waitFor([&] { return !f.preview.busy(); }); require(f.preview.status() == "completed", f.preview.message());
    require(f.preview.report()["firstSample"] == 9600 && f.preview.report()["playedSamples"] == 76800, "trimmed preview coordinates wrong");
    require(f.preview.start(f.baseline(), 0, -1, 320), f.preview.message()); f.preview.cancel();
    waitFor([&] { return !f.preview.busy(); }); require(f.preview.status() == "cancelled" && f.preview.report().empty() && !f.preview.frameAvailable(), "preparation cancel retained success");
    require(f.preview.start(f.baseline(), 0, -1, 320), f.preview.message());
    waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); }); require(f.preview.status() == "playing", f.preview.message());
    f.preview.pause(true); f.preview.cancel(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "cancelled" && !f.projects.audioIoBusy(), "pause cancel leaked device lock");
    require(f.preview.start(f.baseline(), 0, -1, 320), f.preview.message());
    waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); }); require(f.preview.status() == "playing", f.preview.message());
    QString originalPath;
    for (const auto& value : f.projects.mediaAssets()) {
        const auto asset = value.toMap();
        if (asset["mediaType"] == "audio") originalPath = QDir(f.projects.currentProjectPath()).filePath(asset["relativePath"].toString());
    }
    const auto original = bytes(originalPath); QFile originalFile(originalPath);
    require(originalFile.open(QIODevice::ReadWrite) && originalFile.seek(45) && originalFile.write("x", 1) == 1, originalFile.errorString()); originalFile.close();
    waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "failed" && f.preview.report().empty() && !f.preview.frameAvailable(), "modified original accepted after playback");
    require(originalFile.open(QIODevice::WriteOnly | QIODevice::Truncate) && originalFile.write(original) == original.size(), "restore test original"); originalFile.close();
    auto old = f.baseline(); require(f.projects.renameEditSequence(old, "New name"), f.projects.errorMessage());
    require(!f.preview.start(old, 0, -1, 320), "stale context played");
    workers.picture = f.root.filePath("absent-picture-worker.exe"); SequencePreviewController missing(&f.projects, nullptr, workers);
    require(missing.start(f.baseline(), 0, 5, 320), missing.message()); waitFor([&] { return !missing.busy(); });
    require(missing.status() == "failed" && !missing.report()["playbackCompleted"].toBool(), "missing engine accepted");
    require(f.preview.start(f.baseline(), 0, 5, 320), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed", f.preview.message());
    old = f.baseline(); require(f.projects.renameEditSequence(old, "After playback"), f.projects.errorMessage());
    require(f.preview.status() == "stale" && f.preview.report().empty() && !f.preview.frameAvailable(), "old completed preview retained");
    require(f.projects.removeEditSequenceTrack(f.baseline(), f.track("audio"), true), f.projects.errorMessage());
    require(f.preview.start(f.baseline(), 0, 5, 320), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report()["playedSamples"] == 9600, "video-only silent clock failed: " + f.preview.message());
    f.version = f.projects.createEditSequence(f.projects.editSequenceSnapshot(), "Fractional audio tail", "中文", 30000, 1001, 1080, 1920);
    require(!f.version.isEmpty(), f.projects.errorMessage());
    const auto key = f.sources.choices(f.baseline(), "audio")[0].toMap()["key"].toString();
    require(f.sources.add(f.baseline(), f.track("audio"), key, 0, 0), f.sources.message());
    waitFor([&] { return !f.sources.busy(); }); require(f.sources.status() == "completed", f.sources.message());
    require(f.preview.start(f.baseline(), 7, 17, 320), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report()["playedSamples"] == 16016
        && f.preview.report()["firstSample"] == 11211 && f.preview.frames()->state().image.size() == QSize(180, 320),
        "fractional/portrait actual playback failed: " + f.preview.message());
    require(f.sources.add(f.baseline(), f.track("audio"), key, 0, 144000), f.sources.message());
    waitFor([&] { return !f.sources.busy(); }); require(f.sources.status() == "completed", f.sources.message());
    // 从第 3 帧起预览 132 帧，必须跨过 128 帧块边界，并在同一设备会话内继续。
    require(f.preview.start(f.baseline(), 3, 135, 320), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report()["playedSamples"] == 211411,
        "picture block boundary broke continuous playback: " + f.preview.message());
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SequencePreviewTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.filePath("user"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.filePath("system"));
    try {
        require(argc == 5, "expected probe/mix/picture/encoder");
        SequencePreviewWorkers workers{QString::fromLocal8Bit(argv[1]), QString::fromLocal8Bit(argv[2]), QString::fromLocal8Bit(argv[3])};
        Fixture fixture(workers, QString::fromLocal8Bit(argv[4])); plans(fixture); actualPlayback(fixture); persistentPictures(fixture, workers);
        actualSubtitles(fixture); controls(fixture, workers);
        std::cout << "Real sequence preview, scaled picture, device clock, pause/cancel/retry passed.\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
