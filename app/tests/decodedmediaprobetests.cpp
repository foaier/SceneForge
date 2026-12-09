#include "../src/media/decodedmediaprobe.h"
#include "../src/media/decodedwavecache.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool condition, const QString& message, std::source_location line = std::source_location::current())
{ if (!condition) throw std::runtime_error((QString::number(line.line()) + ": " + message).toStdString()); }
void write(const QString& path, const QByteArray& value)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(value) == value.size(), file.errorString()); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
QByteArray run(const QString& program, const QStringList& arguments, int expected = 0)
{
    QProcess process; process.start(program, arguments);
    require(process.waitForStarted(10000) && process.waitForFinished(60000), "process failed or timed out");
    require(process.exitStatus() == QProcess::NormalExit && process.exitCode() == expected, QString::fromUtf8(process.readAllStandardError()));
    return process.readAllStandardOutput();
}
struct Fixture {
    QTemporaryDir root;
    QString ffmpeg, worker;
    std::atomic_bool cancelled{false};
    Fixture(const QString& ff, const QString& child) : ffmpeg(ff), worker(child) { require(root.isValid(), "temp directory"); }
    QString file(const QString& name) const { return root.filePath(name); }
    void generate(QStringList arguments) const
    { run(ffmpeg, QStringList{"-nostdin", "-v", "error", "-y", "-filter_threads", "2", "-filter_complex_threads", "2"} + arguments); }
    DecodedProbeRequest request(const QString& name, int stream = 0) const
    {
        const auto path = file(name); const auto data = read(path);
        return {path, QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex()), data.size(), stream, 120000};
    }
    DecodedStreamProbe probe(const QString& name, int stream = 0)
    {
        DecodedStreamProbe result; QString error;
        if (!probeDecodedMedia(request(name, stream), cancelled, &result, &error)) require(false, name + ": " + error);
        require(result.revisionId == decodedProbeRevision(result), "receipt revision is not reproducible");
        return result;
    }
};
void audio(Fixture& f)
{
    f.generate({"-f", "lavfi", "-i", "sine=frequency=997:sample_rate=44100:duration=2", "-af", "atrim=end_sample=30017",
        "-ac", "2", "-c:a", "pcm_s24le", f.file("original.wav")});
    const auto original = f.probe("original.wav");
    require(original.mediaType == "audio" && original.sampleCount == 30017 && original.sampleRate == 44100
        && original.channels == 2 && original.timestampsKnown && original.continuous && original.endKnown,
        QString::fromUtf8(QJsonDocument(decodedProbeJson(original)).toJson()));
    require(f.probe("original.wav").revisionId == original.revisionId, "same decode changed identity");
    for (const auto& extension : {"mp3", "m4a", "aac"}) {
        const auto name = QString("compressed.") + extension;
        f.generate({"-i", f.file("original.wav"), "-c:a", extension == QString("mp3") ? "libmp3lame" : "aac", "-b:a", "128k", f.file(name)});
        const auto result = f.probe(name);
        f.generate({"-i", f.file(name), "-map", "0:0", "-c:a", "pcm_f32le", "-f", "f32le", f.file("reference.raw")});
        const auto count = QFileInfo(f.file("reference.raw")).size() / (4 * result.channels);
        require(result.sampleCount == count && result.sampleRate == 44100 && result.channels == 2 && result.continuous
            && result.timestampsKnown && result.endKnown, "compressed count/timing differs from actual CLI decoding: " + name);
        std::cout << "PASS " << extension << " samples=" << count << " frames=" << result.frameCount << '\n';
    }
    auto altered = original; altered.decoderId += ":changed";
    require(decodedProbeRevision(altered) != original.revisionId, "runtime identity not bound");
    altered = original; altered.streamIndex++;
    require(decodedProbeRevision(altered) != original.revisionId, "stream identity not bound");
    auto data = read(f.file("original.wav")); data[data.size() - 1] = data.back() ^ 1; write(f.file("altered.wav"), data);
    require(f.probe("altered.wav").revisionId != original.revisionId, "same-size source edit did not change revision");
    std::cout << "PASS exact WAV samples, stable revisions, actual compressed padding and source/runtime/stream identity\n";
}
void video(Fixture& f)
{
    f.generate({"-f", "lavfi", "-i", "testsrc2=size=96x64:rate=30000/1001", "-frames:v", "61",
        "-vf", "setparams=color_primaries=bt709:color_trc=bt709:colorspace=bt709:range=tv", "-c:v", "ffv1", "-threads", "2",
        "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-color_range", "tv", f.file("fractional.mkv")});
    const auto result = f.probe("fractional.mkv");
    require(result.mediaType == "video" && result.frameCount == 61 && result.width == 96 && result.height == 64
        && result.frameRate == FrameRate{30000, 1001} && result.constantFrameRate && result.continuous && result.endKnown && result.progressive,
        QString::fromUtf8(QJsonDocument(decodedProbeJson(result)).toJson()));
    require(result.attributes["video"].toObject()["colorTransfer"].toString() == "bt709",
        "lost actual color tags: " + QString::fromUtf8(QJsonDocument(result.attributes).toJson()));
    f.generate({"-i", f.file("fractional.mkv"), "-c:v", "mpeg4", "-bf", "2", "-threads", "2",
        "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-movflags", "+write_colr", f.file("reordered.mp4")});
    const auto bframes = f.probe("reordered.mp4");
    require(bframes.frameCount == 61 && bframes.constantFrameRate && bframes.continuous, "decoder drain or B-frame PTS failed");
    require(bframes.attributes["video"].toObject()["colorTransfer"].toString() == "bt709", "explicit MP4 transfer tag lost");
    f.generate({"-f", "lavfi", "-i", "testsrc2=size=96x64:rate=25:duration=2", "-vf", "select=not(eq(n\\,10)+eq(n\\,11)+eq(n\\,25))",
        "-fps_mode", "vfr", "-c:v", "ffv1", "-threads", "2", f.file("gaps.mkv")});
    const auto gaps = f.probe("gaps.mkv");
    require(gaps.frameCount == 47 && !gaps.constantFrameRate && !gaps.continuous && gaps.timestampsKnown,
        "variable frame times certified as CFR");
    require(gaps.attributes["video"].toObject()["colorTransfer"].toString() != "bt709", "unknown color guessed as bt709");
    f.generate({"-display_rotation:v:0", "90", "-i", f.file("reordered.mp4"), "-c", "copy", f.file("rotated.mp4")});
    const auto rotated = f.probe("rotated.mp4");
    require(rotated.attributes["video"].toObject()["displayMatrixPresent"] == true, "rotation not retained");
    f.generate({"-i", f.file("fractional.mkv"), "-i", f.file("original.wav"), "-map", "0:v:0", "-map", "1:a:0", "-c", "copy", f.file("multiple.mkv")});
    require(f.probe("multiple.mkv", 0).frameCount == 61 && f.probe("multiple.mkv", 1).sampleCount == 30017,
        "explicit selection lost actual stream");
    std::cout << "PASS fractional CFR, reordered frames, VFR gaps, unknown color, rotation and explicit multiple streams\n";
}
void failures(Fixture& f)
{
    const auto baseline = f.probe("fractional.mkv"); const auto expected = decodedProbeJson(baseline);
    DecodedStreamProbe result = baseline; QString error;
    const auto reject = [&](const DecodedProbeRequest& request) {
        require(!probeDecodedMedia(request, f.cancelled, &result, &error) && !error.isEmpty()
            && decodedProbeJson(result) == expected, "failure published a partial result");
    };
    auto request = f.request("fractional.mkv"); request.sha256 = QString(64, '0'); reject(request);
    request = f.request("fractional.mkv"); request.fileSize--; reject(request);
    request = f.request("multiple.mkv", 2); reject(request);
    request = f.request("fractional.mkv"); request.timeoutMilliseconds = 0; reject(request);
    request = f.request("fractional.mkv"); request.timeoutMilliseconds = 1; reject(request);
    request = f.request("fractional.mkv"); f.cancelled = true; reject(request); f.cancelled = false;
    qint64 progressed = 0;
    require(!probeDecodedMedia(request, f.cancelled, &result, &error, [&](qint64 count) { progressed = count; if (count == 7) f.cancelled = true; })
        && progressed == 7 && error.contains(QStringLiteral("取消")) && decodedProbeJson(result) == expected,
        "mid-decode cancellation not observed");
    f.cancelled = false;
    auto changed = read(request.path); changed[changed.size() - 1] = changed.back() ^ 1;
    const auto original = read(request.path);
    require(!probeDecodedMedia(request, f.cancelled, &result, &error, [&](qint64 count) { if (count == 60) write(request.path, changed); })
        && decodedProbeJson(result) == expected, "source changed during decode accepted");
    write(request.path, original);
    require(f.probe("fractional.mkv").revisionId == baseline.revisionId, "retry after failure differs");
    write(f.file("external.m3u8"), "#EXTM3U\n#EXT-X-TARGETDURATION:1\n#EXTINF:1,\nhttp://127.0.0.1:9/not-allowed.ts\n#EXT-X-ENDLIST\n");
    reject(f.request("external.m3u8"));
    write(f.file("bad.wav"), "RIFF\0\0\0\0WAVEbroken"); reject(f.request("bad.wav"));
    require(read(request.path) == original, "probe modified original");
    f.generate({"-f", "lavfi", "-i", "sine=sample_rate=48000:duration=0.3", "-c:a", "aac", f.file("other-rate.aac")});
    write(f.file("changed-rate.aac"), read(f.file("compressed.aac")) + read(f.file("other-rate.aac")));
    reject(f.request("changed-rate.aac"));
    const auto wave = read(f.file("original.wav")); write(f.file("truncated.wav"), wave.first(wave.size() / 2));
    reject(f.request("truncated.wav"));
    std::cout << "PASS wrong digest/length/stream, deadlines, actual mid-decode cancellation, source replacement, retry, malformed/secondary input\n";
}
void worker(Fixture& f)
{
    const auto request = f.request("original.wav");
    QJsonObject object{{"formatVersion", 1}, {"path", request.path}, {"sha256", request.sha256},
        {"fileSize", request.fileSize}, {"streamIndex", 0}, {"timeoutMilliseconds", 120000}, {"trimAudioPadding", false}};
    const auto path = f.file("request.json"); write(path, QJsonDocument(object).toJson());
    const auto response = QJsonDocument::fromJson(run(f.worker, {path})).object();
    require(response["ok"] == true && response["probe"].toObject() == decodedProbeJson(f.probe("original.wav")), "worker receipt differs");
    object["streamIndex"] = 0.5; write(path, QJsonDocument(object).toJson());
    require(QJsonDocument::fromJson(run(f.worker, {path}, 1)).object()["ok"] == false, "worker rounded stream index");
    object["streamIndex"] = 0; object["unknown"] = true; write(path, QJsonDocument(object).toJson());
    require(QJsonDocument::fromJson(run(f.worker, {path}, 1)).object()["ok"] == false, "worker ignored unknown field");
    std::cout << "PASS worker protocol with real media, bounded request and strict numeric/field validation\n";
}
void waveCaches(Fixture& f)
{
    QString error;
    for (const auto& name : {"original.wav", "compressed.mp3", "compressed.m4a", "compressed.aac"}) {
        const auto expected = f.probe(name); const auto input = f.request(name); DecodedWaveResult output;
        const auto destination = f.file(QString(name) + ".decoded.wav"); const auto original = read(input.path);
        if (!writeDecodedWaveCache(input, expected, destination, 1024 * 1024, f.cancelled, &output, &error)) require(false, error);
        const auto bytes = read(destination);
        require(bytes.size() == 44 + expected.sampleCount * 8 && output.fileSize == bytes.size()
            && output.sha256 == QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex())
            && decodedProbeJson(output.source) == decodedProbeJson(expected), "cache receipt does not describe exact source/output");
        f.generate({"-i", input.path, "-map", "0:0", "-c:a", "pcm_f32le", "-f", "f32le", f.file("reference.raw")});
        require(bytes.mid(44) == read(f.file("reference.raw")), "cache differs from independently invoked native-rate float decode");
        const auto receipt = output.sha256;
        require(!writeDecodedWaveCache(input, expected, destination, 1024 * 1024, f.cancelled, &output, &error)
            && read(destination) == bytes && output.sha256 == receipt, "overwrote existing cache");
        require(!writeDecodedWaveCache(input, expected, destination + ".small", 45, f.cancelled, &output, &error)
            && !QFile::exists(destination + ".small.part"), "ignored cache byte limit");
        qint64 count = 0;
        require(!writeDecodedWaveCache(input, expected, destination + ".cancel", 1024 * 1024, f.cancelled, &output, &error,
            [&](qint64 frames) { count = frames; f.cancelled = true; }) && count > 0 && output.sha256 == receipt
            && !QFile::exists(destination + ".cancel") && !QFile::exists(destination + ".cancel.part"), "partial cache survived actual cancellation");
        f.cancelled = false;
        require(!writeDecodedWaveCache(input, expected, destination + ".race", 1024 * 1024, f.cancelled, &output, &error,
            [&](qint64 frames) { if (frames == 1) write(destination + ".race", "existing user file"); })
            && read(destination + ".race") == "existing user file" && !QFile::exists(destination + ".race.part"), "late target was replaced");
        auto changed = expected; changed.decoderId.replace(changed.decoderId.size() - 1, 1, changed.decoderId.back() == '0' ? "1" : "0");
        changed.revisionId = decodedProbeRevision(changed);
        require(!writeDecodedWaveCache(input, changed, destination + ".stale", 1024 * 1024, f.cancelled, &output, &error)
            && !QFile::exists(destination + ".stale") && !QFile::exists(destination + ".stale.part"), "stale source revision published cache");
        require(read(input.path) == original, "cache modified original");
    }
    auto floatWave = read(f.file("original.wav.decoded.wav"));
    floatWave.replace(44, 4, QByteArray::fromHex("0000c07f")); write(f.file("nonfinite.wav"), floatWave);
    auto expected = f.probe("nonfinite.wav"); DecodedWaveResult output;
    require(!writeDecodedWaveCache(f.request("nonfinite.wav"), expected, f.file("nonfinite-cache.wav"), 1024 * 1024,
        f.cancelled, &output, &error) && !QFile::exists(f.file("nonfinite-cache.wav.part")), "nonfinite decoded audio accepted");
    floatWave.replace(44, 4, QByteArray::fromHex("0000a03f")); write(f.file("headroom.wav"), floatWave);
    expected = f.probe("headroom.wav");
    require(writeDecodedWaveCache(f.request("headroom.wav"), expected, f.file("headroom-cache.wav"), 1024 * 1024,
        f.cancelled, &output, &error) && read(f.file("headroom-cache.wav")).mid(44, 4) == QByteArray::fromHex("0000a03f"),
        "float headroom was clipped");
    write(f.file("occupied-cache.wav.part"), "unowned temporary file");
    require(!writeDecodedWaveCache(f.request("headroom.wav"), expected, f.file("occupied-cache.wav"), 1024 * 1024,
        f.cancelled, &output, &error) && read(f.file("occupied-cache.wav.part")) == "unowned temporary file", "existing temporary file removed");
    std::cout << "PASS WAV/MP3/M4A/ADTS native-rate float caches vs independent decoder, exact counts/padding, byte budget, cancellation, stale revision and late target protection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try {
        require(application.arguments().size() == 3, "ffmpeg/worker paths required");
        Fixture fixture(application.arguments()[1], application.arguments()[2]);
        audio(fixture); video(fixture); failures(fixture); worker(fixture); waveCaches(fixture);
        return 0;
    } catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
