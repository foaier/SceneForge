#include "../src/media/mediacompatibility.h"
#include "../src/media/mediacapabilitycontroller.h"
#include "../src/media/decodedmediaprobeclient.h"
#include "../src/media/sequencesourcecontroller.h"
#include "../src/media/sequencepreviewcontroller.h"
#include "../src/project/projectcontroller.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <functional>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer clock; clock.start();
    while (!done() && clock.elapsed() < 45000) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); }
    require(done(), "asynchronous timeout");
}
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), file.errorString()); }
struct MediaFixture {
    QTemporaryDir root; QString worker, encoder; std::atomic_bool cancelled{false};
    MediaFixture(QString child, QString ffmpeg) : worker(std::move(child)), encoder(std::move(ffmpeg)) { require(root.isValid(), "temporary directory"); }
    QString path(const QString& name) const { return root.filePath(name); }
    void encode(QStringList args) {
        QProcess process; process.start(encoder, QStringList{"-nostdin", "-v", "error", "-y", "-filter_threads", "1", "-threads", "2"} + args);
        require(process.waitForFinished(30000) && process.exitCode() == 0, QString::fromUtf8(process.readAllStandardError()));
    }
    media::DecodedProbeRequest request(const QString& name, int stream = 0) {
        const auto bytes = read(path(name));
        return {path(name), QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()), bytes.size(), stream};
    }
    media::DecodedStreamProbe probe(const QString& name, int stream = 0) {
        media::DecodedStreamProbe value; QString error;
        require(media::probeMediaInWorker(worker, request(name, stream), cancelled, &value, &error), error); return value;
    }
    void video(const QString& name, const QString& transfer, const QString& pixel = "yuv420p") {
        const bool hdr = transfer == "smpte2084" || transfer == "arib-std-b67";
        const auto primaries = hdr ? "bt2020" : "bt709", space = hdr ? "bt2020nc" : "bt709";
        encode({"-f", "lavfi", "-i", "testsrc2=size=96x64:rate=25:duration=0.2", "-vf",
            QString("setsar=1,setfield=prog,setparams=range=limited:color_primaries=%1:color_trc=%2:colorspace=%3").arg(primaries, transfer, space),
            "-c:v", "ffv1", "-level", "3", "-pix_fmt", pixel, "-color_primaries", primaries, "-colorspace", space,
            "-color_trc", transfer, "-color_range", "tv", "-chroma_sample_location", "left", path(name)});
    }
};
void inventoryAndPolicy(MediaFixture& f)
{
    f.encode({"-f", "lavfi", "-i", "anullsrc=r=48000:cl=stereo", "-t", "0.2", "-c:a", "pcm_s16le", f.path("stereo.wav")});
    f.video("sdr.mkv", "bt709"); f.video("hlg.mkv", "arib-std-b67", "yuv420p10le");
    f.video("pq.mkv", "smpte2084", "yuv420p10le"); f.video("444.mkv", "bt709", "yuv444p");
    f.encode({"-f", "lavfi", "-i", "testsrc2=size=96x64:rate=25:duration=0.2", "-c:v", "ffv1", f.path("unknown.mkv")});
    write(f.path("captions.srt"), "1\n00:00:00,000 --> 00:00:00,200\ncaption\n");
    f.encode({"-i", f.path("sdr.mkv"), "-i", f.path("stereo.wav"), "-i", f.path("captions.srt"), "-map", "0:v", "-map", "1:a", "-map", "2:s",
        "-c", "copy", "-metadata:s:a:0", "language=eng", f.path("multiple.mkv")});
    media::MediaStreamInventory streams; QString error;
    require(media::inspectMediaStreamsInWorker(f.worker, f.request("multiple.mkv"), f.cancelled, &streams, &error), error);
    require(streams.streams.size() == 3 && streams.streams[0].type == "video" && streams.streams[1].type == "audio"
        && streams.streams[2].type == "subtitle" && streams.streams[1].language == "eng", "actual stream inventory missing");
    const auto rows = media::describeMediaStreams(streams);
    require(rows[0].toMap()["status"] == "pending" && !rows[2].toMap()["canInspect"].toBool(), "header or subtitle certified for processing");
    const auto original = streams;
    auto altered = media::mediaStreamInventoryJson(streams); altered["unexpected"] = 1;
    require(!media::readMediaStreamInventory(altered, &streams, &error) && streams == original, "bad inventory changed output");
    altered = media::mediaStreamInventoryJson(streams); altered["fileSize"] = 1.5;
    require(!media::readMediaStreamInventory(altered, &streams, &error) && streams == original, "fractional inventory accepted");
    auto request = f.request("multiple.mkv"); request.sha256 = QString(64, '0');
    require(!media::inspectMediaStreamsInWorker(f.worker, request, f.cancelled, &streams, &error) && streams == original, "wrong source inventory published");
    f.cancelled.store(true);
    require(!media::inspectMediaStreamsInWorker(f.worker, f.request("multiple.mkv"), f.cancelled, &streams, &error) && streams == original, "cancelled inventory published");
    f.cancelled.store(false);
    const project::SequenceFormat format{320, 180, 2, {25, 1}};
    const auto sdr = f.probe("sdr.mkv");
    require(media::assessMediaCompatibility(sdr, format).status == media::MediaSupportStatus::Supported,
        "known SDR rejected: " + media::describeMediaCompatibility(sdr, format)["description"].toString());
    for (const auto& name : {"hlg.mkv", "pq.mkv"}) {
        const auto report = media::describeMediaCompatibility(f.probe(name), format);
        require(report["status"] == "limited" && report["requiresConfirmation"].toBool()
            && report["description"].toString().contains("1000"), "HDR conversion silently allowed");
    }
    const auto unknown = media::describeMediaCompatibility(f.probe("unknown.mkv"), format);
    require(unknown["status"] == "pending" && !unknown["canProcess"].toBool(), "unknown color inferred");
    bool unknownTransfer = false;
    for (const auto& row : unknown["facts"].toList()) if (row.toMap()["key"] == "colorTransfer")
        unknownTransfer = !row.toMap()["known"].toBool() && row.toMap()["value"] == QStringLiteral("未知");
    require(unknownTransfer, "unknown field not explicitly shown");
    require(media::describeMediaCompatibility(f.probe("444.mkv"), format)["status"] == "unsupported", "unsupported pixel format allowed");
    f.encode({"-f", "lavfi", "-i", "anullsrc=r=192000:cl=5.1", "-t", "0.1", "-c:a", "pcm_s24le", f.path("surround.wav")});
    require(media::describeMediaCompatibility(f.probe("surround.wav"), format)["status"] == "unsupported", "inspection-only audio certified for timeline");
    f.encode({"-f", "lavfi", "-i", "testsrc2=size=96x64:rate=25:duration=0.4", "-vf", "select=not(eq(n\\,3))", "-fps_mode", "vfr",
        "-c:v", "ffv1", f.path("vfr.mkv")});
    const auto variable = media::describeMediaCompatibility(f.probe("vfr.mkv"), format);
    require(!variable["canProcess"].toBool(), "variable timing accepted for precise timeline");
    f.encode({"-f", "lavfi", "-i", "color=c=red:size=4096x2160:rate=25", "-frames:v", "2", "-vf",
        "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p", "-color_primaries", "bt709", "-colorspace", "bt709", "-color_trc", "bt709",
        "-color_range", "tv", "-chroma_sample_location", "left", f.path("high-resolution.mkv")});
    require(media::describeMediaCompatibility(f.probe("high-resolution.mkv"), format)["status"] == "limited", "high-resolution limits silently certified");
    const auto stereo = f.probe("stereo.wav");
    require(media::assessMediaCompatibility(stereo, {320, 180, 1, {25, 1}}).status == media::MediaSupportStatus::Limited,
        "stereo downmix needs confirmation");
    const auto supported = media::describeMediaCompatibility(sdr, format);
    for (const auto& value : supported["operations"].toList()) {
        const auto op = value.toMap();
        if (op["key"] == "export") require(op["status"] == "limited" && op["allowed"].toBool()
            && op["requiresConfirmation"].toBool() && op["description"].toString().contains("PCM WAV"),
            "sequence export operation limits or PCM WAV output were not disclosed");
        if (op["key"] == "proxy" || op["key"] == "proxyPreview") require(op["status"] == "limited" && op["allowed"].toBool() && op["requiresConfirmation"].toBool(), "proxy plan limits not shown");
    }
    std::cout << "PASS actual multi-stream/subtitle inventory, strict receipts, cancellation, SDR/HDR/unknown/unsupported operation states\n";
}
struct ProjectFixture {
    project::ProjectController projects; media::SequenceSourceController sources; media::MediaCapabilityController capabilities;
    QString version, shot;
    explicit ProjectFixture(const QString& worker, const QString& root) : sources(&projects, nullptr, worker), capabilities(&projects, nullptr, worker) {
        require(projects.setLibraryRoot(root) && projects.createProject("Media support", {}, "series") && projects.createScene()
            && projects.createShot(projects.scenes()[0].toMap()["id"].toString()), projects.errorMessage());
        shot = projects.shots()[0].toMap()["id"].toString();
        version = projects.createEditSequence(projects.editSequenceSnapshot(), "Cut", "中文", 25, 1, 320, 180);
        require(!version.isEmpty(), projects.errorMessage());
    }
    QVariantMap baseline() { return projects.editSequenceSnapshot(version); }
    QString import(const QString& path, const QString& type) {
        require(projects.importShotMediaAsset(shot, type, QUrl::fromLocalFile(path), type == "video" ? "video_reference" : "audio_other"), projects.errorMessage());
        return projects.mediaAssets().last().toMap()["id"].toString();
    }
    void addAudio() {
        const auto tracks = baseline()["sequence"].toMap()["audioTracks"].toList();
        const auto choices = sources.choices(baseline(), "audio"); require(!choices.isEmpty(), "source choices");
        require(sources.add(baseline(), tracks[0].toMap()["id"].toString(), choices.first().toMap()["key"].toString(), 0, 0), sources.message());
        waitFor([&] { return !sources.busy(); });
    }
};
void inspectionAndConfirmation(MediaFixture& media)
{
    ProjectFixture f(media.worker, media.path("projects")); auto& p = f.projects;
    const auto id = f.import(media.path("multiple.mkv"), "video");
    const auto before = f.baseline(); const auto history = p.editSequenceHistory(before);
    require(f.capabilities.inspect(before, id, -1), f.capabilities.message()); waitFor([&] { return !f.capabilities.busy(); });
    require(f.capabilities.status() == "completed" && f.capabilities.streams().size() == 3
        && f.capabilities.report()["status"] == "pending", f.capabilities.message());
    require(f.capabilities.inspect(before, id, 0), f.capabilities.message()); waitFor([&] { return !f.capabilities.busy(); });
    require(f.capabilities.report()["status"] == "supported" && !f.capabilities.checkedAt().isEmpty()
        && f.baseline() == before && p.editSequenceHistory(before) == history, "inspection mutated history or omitted facts");
    require(f.capabilities.inspect(before, id, 2), f.capabilities.message()); waitFor([&] { return !f.capabilities.busy(); });
    require(f.capabilities.status() == "failed" && !f.capabilities.report()["canProcess"].toBool(), "unsupported subtitle processing");
    require(f.capabilities.inspect(before, id, 1), f.capabilities.message()); f.capabilities.cancel(); waitFor([&] { return !f.capabilities.busy(); });
    require(f.capabilities.status() == "cancelled" && f.capabilities.report().isEmpty() && !p.audioIoBusy(), "cancelled inspection leaked state");
    require(p.renameEditSequence(before, "Changed") && !f.capabilities.inspect(before, id, 0), "stale inspection accepted");
    f.import(media.path("stereo.wav"), "audio");
    require(p.changeEditSequenceFormat(f.baseline(), {{"width", 320}, {"height", 180}, {"channels", 1}, {"rateNumerator", 25}, {"rateDenominator", 1}}, true), p.errorMessage());
    const auto original = f.baseline(); f.addAudio();
    require(f.sources.status() == "confirmation_required" && f.baseline() == original && !p.audioIoBusy(), "limited addition wrote before confirmation");
    const auto token = f.sources.reviewToken();
    require(!f.sources.confirmLimited(token, false) && !f.sources.confirmLimited("wrong", true) && f.baseline() == original, "unconfirmed operation saved");
    require(p.renameEditSequence(f.baseline(), "Stale confirmation") && f.sources.status() == "stale"
        && !f.sources.confirmLimited(token, true), "stale confirmation applied");
    f.addAudio(); require(f.sources.status() == "confirmation_required", f.sources.message());
    require(f.sources.confirmLimited(f.sources.reviewToken(), true), f.sources.message()); waitFor([&] { return !f.sources.busy(); });
    require(f.sources.status() == "completed" && f.baseline()["sequence"].toMap()["audioTracks"].toList()[0].toMap()["clips"].toList().size() == 1,
        f.sources.message());
    require(!f.sources.confirmLimited(token, true), "old consent reused");
    require(p.undoEditSequence(f.baseline()), p.errorMessage());
    require(f.baseline()["sequence"].toMap()["audioTracks"].toList()[0].toMap()["clips"].toList().isEmpty(), "confirmed add not undoable");
    f.addAudio(); const auto pending = f.sources.reviewToken();
    const auto asset = p.mediaAssets().last().toMap(); const auto path = QDir(p.currentProjectPath()).filePath(asset["relativePath"].toString());
    const auto bytes = read(path); auto modified = bytes; modified[modified.size() - 1] = modified.back() ^ 1; write(path, modified);
    const auto baseline = f.baseline();
    require(f.sources.confirmLimited(pending, true), f.sources.message()); waitFor([&] { return !f.sources.busy(); });
    require(f.sources.status() == "failed" && f.baseline() == baseline, "changed original accepted after consent"); write(path, bytes);
    f.sources.clearReview();
    std::cout << "PASS read-only inspection, unsupported stream, cancellation, stale context, explicit limited confirmation, revalidation and undo\n";
}
void previewConsent(MediaFixture& media, const QString& mixWorker, const QString& pictureWorker)
{
    ProjectFixture f(media.worker, media.path("preview-projects")); f.import(media.path("stereo.wav"), "audio");
    f.addAudio(); require(f.sources.status() == "completed", f.sources.message());
    require(f.projects.changeEditSequenceFormat(f.baseline(), {{"width", 320}, {"height", 180}, {"channels", 1}, {"rateNumerator", 25}, {"rateDenominator", 1}}, true), f.projects.errorMessage());
    media::SequencePreviewController preview(&f.projects, nullptr, {media.worker, mixWorker, pictureWorker});
    const auto baseline = f.baseline();
    require(preview.start(baseline, 0, 5, 320), preview.message()); waitFor([&] { return !preview.busy(); });
    require(preview.status() == "confirmation_required" && !preview.frameAvailable() && f.baseline() == baseline, "limited preview started before confirmation");
    const auto digest = preview.report()["compatibility"].toMap()["digest"].toString();
    require(!preview.confirmLimited(digest, false) && !preview.confirmLimited("wrong", true), "preview consent bypass");
    require(preview.confirmLimited(digest, true), preview.message()); waitFor([&] { return !preview.busy(); });
    require(preview.status() == "completed" && preview.report()["playbackCompleted"].toBool() && f.baseline() == baseline,
        preview.message());
    require(!preview.confirmLimited(digest, true), "preview confirmation reused");
    std::cout << "PASS real sequence preview blocks before conversion, confirms exact range, rechecks originals and completes mono playback\n";
}
void embeddedAudio(MediaFixture& media, const QString& mixWorker, const QString& pictureWorker)
{
    ProjectFixture f(media.worker, media.path("embedded-projects"));
    const auto id = f.import(media.path("multiple.mkv"), "video");
    const auto track = f.baseline()["sequence"].toMap()["audioTracks"].toList()[0].toMap()["id"].toString();
    const auto options = f.sources.choices(f.baseline(), "audio");
    require(options.size() == 1 && options[0].toMap()["assetId"] == id, "embedded audio not selectable");
    const auto key = options[0].toMap()["key"].toString(); const auto original = f.baseline();
    require(f.sources.add(original, track, key, 0, 0), f.sources.message()); waitFor([&] { return !f.sources.busy(); });
    require(f.sources.status() == "failed" && f.baseline() == original, "video stream accepted as audio");
    require(f.sources.add(f.baseline(), track, key, 1, 0), f.sources.message()); waitFor([&] { return !f.sources.busy(); });
    require(f.sources.status() == "completed", f.sources.message());
    media::SequencePreviewController preview(&f.projects, nullptr, {media.worker, mixWorker, pictureWorker});
    require(preview.start(f.baseline(), 0, 5, 320), preview.message()); waitFor([&] { return !preview.busy(); });
    require(preview.status() == "completed" && preview.report()["playedSamples"] == 9600, preview.message());
    const auto saved = f.baseline()["sequence"]; const auto projectPath = f.projects.currentProjectPath();
    require(f.projects.closeProject() && f.projects.openProject(projectPath) && f.baseline()["sequence"] == saved, "embedded source not persisted");
    std::cout << "PASS registered video audio stream selection, wrong-stream rejection, actual isolated audio playback and reopen\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeMediaCompatibilityTests");
    QSettings::setDefaultFormat(QSettings::IniFormat); QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.path());
    try {
        const auto args = application.arguments(); require(args.size() == 5, "expected probe, encoder, mix and picture workers");
        MediaFixture fixture(args[1], args[2]); inventoryAndPolicy(fixture); inspectionAndConfirmation(fixture);
        previewConsent(fixture, args[3], args[4]); embeddedAudio(fixture, args[3], args[4]);
        return 0;
    } catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
