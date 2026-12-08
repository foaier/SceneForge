#include "../src/media/sequenceeffectreferencecontroller.h"
#include "../src/media/decodedmediaprobeclient.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/sequencevideoeffectcodec.h"
#include "../src/project/sequencevideoretime.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <array>
#include <cmath>
#include <functional>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void waitFor(const std::function<bool()>& done)
{
    QElapsedTimer timer; timer.start();
    while (!done() && timer.elapsed() < 30000) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QThread::msleep(2); }
    require(done(), "reference test timed out");
}
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& data)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), file.errorString()); }
struct Fixture {
    QTemporaryDir root;
    ProjectController projects;
    SequenceEffectReferenceController reference;
    QString version, clipId, path;
    QList<SequenceVideoEffect> effects;
    Fixture(const SequenceEffectReferenceWorkers& workers, const QString& encoder, const QString& color = "sdr")
        : reference(&projects, nullptr, workers)
    {
        require(root.isValid(), "temporary directory");
        const auto raw = root.filePath("frames.rgb"), video = root.filePath("frames.mp4");
        QByteArray data;
        for (int frame = 0; frame < 24; ++frame) for (int pixel = 0; pixel < 160 * 90; ++pixel) {
            data.append(char(frame < 12 ? 170 : 12)); data.append(char(24)); data.append(char(frame < 12 ? 12 : 170));
        }
        write(raw, data);
        QString filter = "setsar=1,setfield=prog";
        if (color != "unknown") filter += color == "hdr"
            ? ",setparams=range=limited:color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc"
            : ",setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709";
        QStringList arguments{"-nostdin", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "160x90",
            "-framerate", "24000/1001", "-i", raw, "-vf", filter, "-pix_fmt", "yuv420p", "-c:v", "libopenh264", "-chroma_sample_location", "left"};
        if (color != "unknown") arguments += QStringList{"-colorspace", color == "hdr" ? "bt2020nc" : "bt709",
            "-color_primaries", color == "hdr" ? "bt2020" : "bt709", "-color_trc", color == "hdr" ? "smpte2084" : "bt709", "-color_range", "tv"};
        arguments.append(video); QProcess process; process.start(encoder, arguments);
        require(process.waitForFinished(30000) && process.exitCode() == 0, QString::fromUtf8(process.readAllStandardError()));
        require(projects.setLibraryRoot(root.filePath("library")) && projects.createProject("Reference", {}, "series")
            && projects.createScene() && projects.createShot(projects.scenes()[0].toMap()["id"].toString()), projects.errorMessage());
        const auto shot = projects.shots()[0].toMap()["id"].toString();
        require(projects.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(video), "picture"), projects.errorMessage());
        version = projects.createEditSequence(projects.editSequenceSnapshot(), "Effects", "中文", 50, 1, 320, 180);
        require(!version.isEmpty(), projects.errorMessage());
        const auto asset = projects.mediaAssets()[0].toMap();
        path = QDir(projects.currentProjectPath()).filePath(asset["relativePath"].toString());
        DecodedStreamProbe probe; QString error; std::atomic_bool cancelled{false};
        require(probeMediaInWorker(workers.probe, {path, asset["sha256"].toString(), asset["fileSize"].toLongLong(), 0}, cancelled, &probe, &error), error);
        require(probe.frameRate == FrameRate{24000, 1001} && probe.frameCount == 24, "fixture exact frame count/rate");
        clipId = id(); SequenceVideoClip clip{clipId, shot, {asset["id"].toString(), probe.sha256, probe.revisionId, 0}, probe.frameRate, probe.frameCount, 3, 21, 10};
        const bool appended = projects.appendEditSequenceClip(baseline(), baseline()["sequence"].toMap()["videoTracks"].toList()[0].toMap()["id"].toString(), clip);
        require(appended, projects.errorMessage());
        // 通过正式编辑流程创建倒放与 2 倍速映射；参照仍须按原生帧号读取。
        const QVariantMap retime{{"clipId", clipId}, {"sourceIn", 3}, {"sourceOut", 21}, {"numerator", 2}, {"denominator", 1},
            {"reverse", true}, {"freezeFrame", -1}, {"freezeDuration", 0}};
        const auto review = projects.previewEditSequenceVideoRetime(baseline(), retime);
        require(review["ready"].toBool(), review["error"].toString());
        const bool retimed = projects.applyEditSequenceVideoRetime(baseline(), retime, review["confirmation"].toString());
        require(retimed, projects.errorMessage());
        auto crop = defaultSequenceVideoEffect("crop", 24, id()); crop.parameters["left"].value = .5;
        auto mask = defaultSequenceVideoEffect("mask", 24, id()); mask.mask->inverted = true;
        auto after = defaultSequenceVideoEffect("composite", 24, id()); after.parameters["opacity"].value = 0;
        effects = {crop, mask, after};
    }
    QVariantMap baseline() { return projects.editSequenceSnapshot(version); }
    bool select(double frame, SequenceEffectReferenceController* controller = nullptr) {
        return (controller ? controller : &reference)->select(baseline(), clipId, effects[1].id, sequenceVideoEffectsJson(effects).toVariantList(), frame);
    }
    QImage load(int frame) {
        require(select(frame) && reference.start(), reference.message()); waitFor([&] { return !reference.busy(); });
        QStringList limitations;
        for (const auto& source : reference.compatibility()["sources"].toList()) limitations.append(source.toMap()["description"].toString());
        require(reference.status() == "ready", reference.message() + " " + limitations.join(';'));
        const auto url = reference.imageSource(); auto image = QImage::fromData(QByteArray::fromBase64(url.mid(url.indexOf(',') + 1).toLatin1()), "PNG");
        require(image.size() == QSize(320, 180), "reference canvas size"); return image;
    }
};
void actualAndIdentity(Fixture& f)
{
    const auto before = f.baseline(), history = f.projects.editSequenceHistory(before); const auto original = read(f.path);
    auto picture = f.load(0); auto pixel = picture.pixelColor(240, 90);
    require(pixel.red() > pixel.blue() + 60 && picture.pixelColor(40, 90).lightness() < 2, "native red frame and preceding crop; selected mask or later effect must not apply");
    const auto key = f.reference.requestKey(), image = f.reference.imageSource();
    const auto sampled = f.reference.sampleColor(key, .75, .25, .125, .5);
    require(sampled["ready"].toBool(), sampled["error"].toString());
    // 独立遍历已显示的区域，核对取色结果与画面一致；不调用取色内核计算预期。
    std::array<double, 3> sum{};
    for (int y = 45; y < 135; ++y) for (int x = 240; x < 280; ++x) {
        const auto color = picture.pixelColor(x, y);
        sum[0] += color.redF(); sum[1] += color.greenF(); sum[2] += color.blueF();
    }
    require(sampled["visiblePixels"].toInt() == 40 * 90, "sample outward pixel bounds differ");
    for (int channel = 0; channel < 3; ++channel)
        require(std::abs(sampled[QStringList{"red", "green", "blue"}[channel]].toDouble() - sum[channel] / (40 * 90)) < 2. / 65535,
            "sample does not match displayed native pixels");
    require(!f.reference.sampleColor("old-request", .7, .4, .1, .2)["ready"].toBool()
        && !f.reference.sampleColor(key, .95, .4, .1, .2)["ready"].toBool(), "obsolete or invalid sample accepted");
    f.effects[1].mask->contours[0].points[0] = {.2, .2}; f.effects[1].parameters["feather"].value = .01;
    f.effects[2].parameters["opacity"].value = .8;
    require(f.select(0) && f.reference.requestKey() == key && f.reference.imageSource() == image, "current or later edits cleared valid input frame");
    f.effects[0].parameters["left"].value = 0;
    require(f.select(0) && f.reference.requestKey() != key && f.reference.imageSource().isEmpty(), "preceding edit reused obsolete input frame");
    require(!f.reference.sampleColor(key, .7, .4, .1, .2)["ready"].toBool(), "cleared reference still sampled");
    picture = f.load(23); pixel = picture.pixelColor(40, 90);
    require(pixel.blue() > pixel.red() + 60, "last native blue frame outside trim was retimed/cropped again");
    require(f.baseline() == before && f.projects.editSequenceHistory(before) == history && read(f.path) == original, "reference modified original, saved sequence or history");
    std::cout << "PASS actual fractional-rate frames, reverse/speed isolation, preceding pending effects, stable geometry edits and read-only history\n";
}
void cancellationAndFailure(Fixture& f, SequenceEffectReferenceWorkers workers)
{
    require(f.select(4) && f.reference.start(), f.reference.message());
    require(f.projects.audioIoBusy() && !f.reference.start(), "concurrent reference allowed");
    f.reference.cancel(); waitFor([&] { return !f.reference.busy(); });
    require(f.reference.status() == "cancelled" && f.reference.imageSource().isEmpty() && !f.projects.audioIoBusy(), "cancel left image/lock");
    require(f.select(4) && f.reference.start() && f.select(19), f.reference.message());
    const auto next = f.reference.requestKey(); waitFor([&] { return !f.reference.busy(); });
    require(f.reference.requestKey() == next && f.reference.imageSource().isEmpty() && f.reference.status() == "selected", "stale completion leaked into new selection");
    f.load(19); auto old = f.baseline();
    require(f.projects.renameEditSequence(old, "New revision") && f.reference.imageSource().isEmpty() && !f.reference.selected(), "revision retained old image");
    require(!f.reference.select(old, f.clipId, f.effects[1].id, sequenceVideoEffectsJson(f.effects).toVariantList(), 0), "stale context accepted");
    for (double frame : {-1., .5, 24., std::numeric_limits<double>::infinity()}) require(!f.select(frame), "invalid frame selected");
    workers.picture = f.root.filePath("missing-picture-worker.exe"); SequenceEffectReferenceController missing(&f.projects, nullptr, workers);
    require(f.select(2, &missing) && missing.start(), missing.message()); waitFor([&] { return !missing.busy(); });
    require(missing.status() == "failed" && missing.imageSource().isEmpty() && !f.projects.audioIoBusy(), "missing worker claimed success");
    workers.timeoutMilliseconds = 1; SequenceEffectReferenceController timeout(&f.projects, nullptr, workers);
    require(f.select(2, &timeout) && timeout.start(), timeout.message()); waitFor([&] { return !timeout.busy(); });
    require(timeout.status() == "failed" && timeout.imageSource().isEmpty() && !f.projects.audioIoBusy(), "timeout retained image/lock");
    f.load(3); const auto bytes = read(f.path); auto changed = bytes; changed[changed.size() - 1] ^= char(1); write(f.path, changed);
    require(f.reference.start(), f.reference.message()); waitFor([&] { return !f.reference.busy(); });
    require(f.reference.status() == "failed" && f.reference.imageSource().isEmpty() && f.reference.compatibility().isEmpty(), "changed original reused reference");
    write(f.path, bytes);
    require(f.select(5) && f.reference.start(), f.reference.message()); f.reference.clear(); waitFor([&] { return !f.reference.busy(); });
    require(f.reference.status() == "idle" && !f.reference.selected() && f.reference.imageSource().isEmpty(), "closed editor received old image");
    f.load(5); require(f.projects.createEpisode("Other") && f.reference.imageSource().isEmpty() && !f.reference.selected(), "episode change retained image");
    std::cout << "PASS cancel/retry, stale selection/revision/episode, invalid frame, missing worker, timeout and changed original\n";
}
void compatibility(const SequenceEffectReferenceWorkers& workers, const QString& encoder)
{
    Fixture hdr(workers, encoder, "hdr"); auto& reference = hdr.reference;
    require(hdr.select(0) && reference.start(), reference.message()); waitFor([&] { return !reference.busy(); });
    require(reference.status() == "confirmation_required" && reference.imageSource().isEmpty(), "HDR silently converted before consent");
    auto digest = reference.compatibility()["digest"].toString(); require(!digest.isEmpty(), "missing consent digest");
    require(!reference.confirmLimited(digest, false) && !reference.confirmLimited("wrong", true), "unaccepted or wrong consent applied");
    require(hdr.select(1) && !reference.confirmLimited(digest, true), "old-frame consent reused");
    require(reference.start(), reference.message()); waitFor([&] { return !reference.busy(); });
    digest = reference.compatibility()["digest"].toString();
    require(reference.confirmLimited(digest, true), reference.message()); waitFor([&] { return !reference.busy(); });
    require(reference.status() == "ready" && !reference.imageSource().isEmpty(), reference.message());
    Fixture unknown(workers, encoder, "unknown");
    require(unknown.select(0) && unknown.reference.start(), unknown.reference.message()); waitFor([&] { return !unknown.reference.busy(); });
    require(unknown.reference.status() == "failed" && unknown.reference.imageSource().isEmpty()
        && !unknown.reference.compatibility()["allowed"].toBool(), "unknown color silently treated as Rec709");
    std::cout << "PASS real HDR consent/re-probe with exact identity and unknown-color refusal\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SequenceEffectReferenceTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, settings.filePath("user"));
    QSettings::setPath(QSettings::IniFormat, QSettings::SystemScope, settings.filePath("system"));
    try {
        require(argc == 4, "expected probe/picture/encoder");
        SequenceEffectReferenceWorkers workers{QString::fromLocal8Bit(argv[1]), QString::fromLocal8Bit(argv[2])};
        const auto encoder = QString::fromLocal8Bit(argv[3]);
        Fixture fixture(workers, encoder); actualAndIdentity(fixture); cancellationAndFailure(fixture, workers); compatibility(workers, encoder); return 0;
    } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
