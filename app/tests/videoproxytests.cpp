#include "../src/media/videoproxygenerator.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool value, const QString& message, std::source_location at = std::source_location::current())
{ if (!value) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& data)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), file.errorString()); }
void run(const QString& program, const QStringList& arguments)
{
    QProcess process; process.start(program, arguments);
    require(process.waitForFinished(45000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        QString::fromUtf8(process.readAllStandardError()));
}
struct Fixture {
    QTemporaryDir root;
    QString ffmpeg, worker;
    std::atomic_bool cancelled{false};
    Fixture(QString encoder, QString child) : ffmpeg(std::move(encoder)), worker(std::move(child)) { require(root.isValid(), "temporary directory"); }
    QString path(const QString& name) const { return root.filePath(name); }
    void encode(const QStringList& args) { run(ffmpeg, QStringList{"-nostdin", "-v", "error", "-y", "-filter_threads", "1", "-threads", "2"} + args); }
    DecodedProbeRequest request(const QString& name) {
        const auto bytes = read(path(name));
        return {path(name), QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()), bytes.size(), 0};
    }
    DecodedStreamProbe probe(const QString& name) {
        DecodedStreamProbe value; QString error;
        require(probeDecodedMedia(request(name), cancelled, &value, &error), error); return value;
    }
    void video(const QString& name, const QString& rate, const QString& transfer, const QString& size = "640x360") {
        const bool hdr = transfer != "bt709";
        const QString primary = hdr ? "bt2020" : "bt709", matrix = hdr ? "bt2020nc" : "bt709";
        encode({"-f", "lavfi", "-i", QString("testsrc2=size=%1:rate=%2").arg(size, rate), "-frames:v", "9",
            "-vf", QString("setsar=1,setfield=prog,setparams=range=limited:color_primaries=%1:color_trc=%2:colorspace=%3").arg(primary, transfer, matrix),
            "-c:v", "ffv1", "-level", "3", "-pix_fmt", hdr ? "yuv420p10le" : "yuv420p",
            "-color_range", "tv", "-color_primaries", primary, "-colorspace", matrix, "-color_trc", transfer,
            "-chroma_sample_location", "left", path(name)});
    }
};
void realProxies(Fixture& f)
{
    for (const QString kind : {"bt709", "smpte2084", "arib-std-b67"}) {
        const auto name = kind + ".mkv", resultName = kind + "-proxy.mkv";
        f.video(name, kind == "bt709" ? "30000/1001" : "25", kind);
        const auto bytes = read(f.path(name)); const auto source = f.probe(name); VideoProxyResult result; QString error;
        auto request = f.request(name);
        // 长素材预算须贯穿编码和对应核验，工作进程内部不得残留三分钟上限。
        request.timeoutMilliseconds = 600000;
        require(writeVideoProxy(request, source, 320, f.path(resultName), 32 * 1024 * 1024, f.cancelled, &result, &error), error);
        require(result.proxy.width == 320 && result.proxy.height == 180 && result.proxy.frameCount == 9
            && result.proxy.frameRate == source.frameRate && result.proxy.attributes["video"].toObject()["colorTransfer"] == kind,
            "proxy dimensions, frames, native rate or transfer changed");
        require(read(f.path(name)) == bytes && !QFile::exists(f.path(resultName + ".part")), "source changed or temporary not published");
        const auto pixel = result.proxy.attributes["video"].toObject()["pixelFormat"].toString();
        f.encode({"-i", f.path(name), "-vf", "scale=320:180:flags=bicubic+accurate_rnd", "-pix_fmt", pixel, "-f", "rawvideo", f.path("expected.yuv")});
        f.encode({"-i", f.path(resultName), "-pix_fmt", pixel, "-f", "rawvideo", f.path("actual.yuv")});
        require(read(f.path("expected.yuv")) == read(f.path("actual.yuv")), "proxy frame pixels/order differ from independent scale reference");
        auto wrong = result.proxy; wrong.frameCount -= 1; wrong.revisionId = decodedProbeRevision(wrong);
        require(!validateVideoProxyCorrespondence(source, wrong, result.plan, &error), "wrong frame count accepted");
        auto changedPlan = result.plan; changedPlan.width -= 2;
        require(!validateVideoProxyCorrespondence(source, result.proxy, changedPlan, &error), "different proxy plan accepted");
    }
    std::cout << "PASS actual SDR/PQ/HLG proxies preserve source bytes, native frames/rates/color and match independently scaled pixels\n";
}
void failuresAndGeometry(Fixture& f)
{
    const auto source = f.probe("bt709.mkv"); const auto request = f.request("bt709.mkv");
    VideoProxyResult result; QString error; const auto original = decodedProbeJson(source);
    result.source = source;
    require(!writeVideoProxy(request, source, 320, request.path, 32 * 1024 * 1024, f.cancelled, &result, &error)
        && decodedProbeJson(result.source) == original, "overwrote original or failure output");
    const auto failed = f.path("limited.mkv");
    require(!writeVideoProxy(request, source, 320, failed, 4096, f.cancelled, &result, &error)
        && !QFile::exists(failed) && !QFile::exists(failed + ".part"), "size failure published partial file");
    const auto cancelled = f.path("cancelled.mkv");
    require(!writeVideoProxy(request, source, 320, cancelled, 32 * 1024 * 1024, f.cancelled, &result, &error,
        [&](qint64 count) { if (count >= 3) f.cancelled.store(true); }) && !QFile::exists(cancelled) && !QFile::exists(cancelled + ".part"),
        "cancelled partial proxy retained/published");
    f.cancelled.store(false);
    const auto originalBytes = read(request.path); bool changed = false;
    const auto changedDestination = f.path("changed-original.mkv");
    require(!writeVideoProxy(request, source, 320, changedDestination, 32 * 1024 * 1024, f.cancelled, &result, &error,
        [&](qint64 count) {
            if (count < 3 || changed) return;
            QFile originalFile(request.path);
            require(originalFile.open(QIODevice::ReadWrite) && originalFile.seek(originalBytes.size() - 1), "open source mutation fixture");
            const char byte = char(originalBytes.back() ^ 1);
            require(originalFile.write(&byte, 1) == 1 && originalFile.flush(), "mutate source fixture"); changed = true;
        }) && changed && !QFile::exists(changedDestination) && !QFile::exists(changedDestination + ".part"),
        "original changed during decode but proxy was published");
    write(request.path, originalBytes);
    auto stale = source; stale.frameCount -= 1; stale.revisionId = decodedProbeRevision(stale);
    require(!writeVideoProxy(request, stale, 320, f.path("stale.mkv"), 32 * 1024 * 1024, f.cancelled, &result, &error)
        && !QFile::exists(f.path("stale.mkv")), "stale source baseline used");
    write(f.path("occupied.mkv.part"), "keep unrelated file");
    require(!writeVideoProxy(request, source, 320, f.path("occupied.mkv"), 32 * 1024 * 1024, f.cancelled, &result, &error)
        && read(f.path("occupied.mkv.part")) == "keep unrelated file", "preexisting temporary file removed");
    auto unknown = source; auto video = unknown.attributes["video"].toObject(); video["colorTransfer"] = "unknown";
    unknown.attributes["video"] = video; unknown.revisionId = decodedProbeRevision(unknown);
    require(!writeVideoProxy(request, unknown, 320, f.path("unknown.mkv"), 32 * 1024 * 1024, f.cancelled, &result, &error)
        && !QFile::exists(f.path("unknown.mkv")), "unknown source color inferred");
    for (const auto& size : {"646x362", "360x640", "4096x2160"}) {
        const QString name = QString(size) + ".mkv"; f.video(name, "25", "bt709", size);
        const auto facts = f.probe(name); VideoProxyPlan plan;
        require(makeVideoProxyPlan(facts, 320, &plan, &error), error);
        require(plan.width <= 320 && plan.height <= 320 && plan.width % 2 == 0 && plan.height % 2 == 0, "geometry limit changed");
        require(qint64(plan.width) * plan.aspectNumerator * facts.height == qint64(plan.height) * plan.aspectDenominator * facts.width,
            "proxy display aspect changed");
        require(writeVideoProxy(f.request(name), facts, 320, f.path(name + ".proxy.mkv"), 32 * 1024 * 1024, f.cancelled, &result, &error), error);
        if (QString::fromLatin1(size) == QStringLiteral("4096x2160")) {
            const auto highResolutionProxy = f.path(QStringLiteral("4096x2160.proxy-1920.mkv"));
            require(writeVideoProxy(f.request(name), facts, 1920, highResolutionProxy,
                512 * 1024 * 1024, f.cancelled, &result, &error), error);
            require(result.proxy.width == 1920 && result.proxy.height == 1012 && result.proxy.frameCount == facts.frameCount
                && result.proxy.frameRate == facts.frameRate
                && result.proxy.attributes["video"].toObject()["colorTransfer"] == QStringLiteral("bt709"),
                "UHD proxy did not retain frame timing, color, or bounded dimensions");
            f.encode({"-i", f.path(name), "-vf", "scale=1920:1012:flags=bicubic+accurate_rnd", "-pix_fmt",
                result.proxy.attributes["video"].toObject()["pixelFormat"].toString(), "-f", "rawvideo", f.path("uhd-expected.yuv")});
            f.encode({"-i", highResolutionProxy, "-pix_fmt", result.proxy.attributes["video"].toObject()["pixelFormat"].toString(),
                "-f", "rawvideo", f.path("uhd-actual.yuv")});
            require(read(f.path("uhd-expected.yuv")) == read(f.path("uhd-actual.yuv")),
                "UHD 1920-long-edge proxy differs from independently scaled source frames");
        }
    }
    std::cout << "PASS rejection, size budget, cancellation, partial cleanup, source protection, exact portrait/odd-ratio/UHD and 1920 proxy correspondence\n";
}
void worker(Fixture& f)
{
    const auto request = f.request("bt709.mkv"); const auto source = f.probe("bt709.mkv");
    const QJsonObject json{{"formatVersion", 1}, {"path", request.path}, {"sha256", request.sha256}, {"fileSize", request.fileSize},
        {"streamIndex", 0}, {"timeoutMilliseconds", 600000}, {"trimAudioPadding", false}, {"expectedProbe", decodedProbeJson(source)},
        {"maximumDimension", 320}, {"maximumBytes", 32 * 1024 * 1024}};
    const auto path = f.path("request.json"); write(path, QJsonDocument(json).toJson(QJsonDocument::Compact));
    QProcess process; process.start(f.worker, {"--make-video-proxy", path});
    const bool finished = process.waitForFinished(45000);
    const auto response = process.readAllStandardOutput();
    require(finished && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        QString::fromUtf8(response) + QString::fromUtf8(process.readAllStandardError()));
    const auto object = QJsonDocument::fromJson(response).object();
    require(object["ok"].toBool(), "worker did not return proxy receipt");
    const auto proxy = f.probe("proxy.mkv"); VideoProxyPlan plan; QString error;
    require(makeVideoProxyPlan(source, 320, &plan, &error) && validateVideoProxyCorrespondence(source, proxy, plan, &error), error);
    std::cout << "PASS actual bounded worker generates a verified proxy file\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try {
        const auto args = application.arguments(); require(args.size() == 3, "expected encoder and worker");
        Fixture fixture(args[1], args[2]); realProxies(fixture); failuresAndGeometry(fixture); worker(fixture); return 0;
    } catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
