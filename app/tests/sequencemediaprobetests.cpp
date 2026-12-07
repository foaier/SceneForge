#include "../src/media/sequencemediaprobe.h"
#include "../src/media/decodedwavesnapshot.h"
#include "../src/project/shotmediaasset.h"
#include "../src/platform/mediatemporarydirectory.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <cstdio>
#include <iostream>
#include <source_location>
#include <stdexcept>
#include <thread>

using namespace sceneforge;
using namespace sceneforge::media;
using namespace sceneforge::project;
namespace {
void require(bool condition, const QString& message, std::source_location line = std::source_location::current())
{ if (!condition) throw std::runtime_error((QString::number(line.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), file.errorString()); }
DecodedProbeRequest request(const QString& path)
{
    const auto bytes = read(path);
    return {path, QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex()), bytes.size(), 0, 120000};
}
struct Fixture {
    QTemporaryDir root;
    QString worker, ffmpeg, error;
    ProjectInfo project;
    ProjectDraft draft;
    MediaAssetDraft asset;
    std::atomic_bool cancelled{false};
    DecodedStreamProbe actual;
    Fixture(const QString& executable, const QString& encoder) : worker(executable), ffmpeg(encoder)
    {
        project.id = id(); project.path = root.path();
        const auto input = root.filePath("original.wav"); require(writeSilentWave(input), "write wave");
        require(storeShotMediaAsset(root.path(), input, "audio", &asset, &error), error);
        const auto assetPath = QDir(root.path()).filePath(asset.relativePath);
        if (!probeMediaInWorker(worker, request(assetPath), cancelled, &actual, &error)) require(false, error);
        draft.mediaAssets.append(asset); EpisodeDraft episode; episode.id = id(); draft.episodes.append(episode);
        EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
        sequence.episodeId = episode.id; sequence.name = "Real media sequence"; sequence.language = "中文";
        SequenceAudioClip clip; clip.id = id(); clip.source = {asset.id, asset.sha256, actual.revisionId, 0};
        clip.sourceSampleRate = actual.sampleRate; clip.sourceSampleCount = actual.sampleCount;
        clip.sourceIn = 17; clip.sourceOut = actual.sampleCount - 13;
        auto duplicate = clip; duplicate.id = id(); duplicate.startSample = 48000;
        sequence.audioTracks.append({id(), "Narration", false, {clip, duplicate}});
        draft.editSequences.append(sequence);
    }
    QString version() const { return draft.editSequences[0].versionId; }
};
void integrated(Fixture& f)
{
    SequenceAssetSnapshot snapshot;
    require(snapshot.prepare(f.project, f.draft, f.version(), f.cancelled, &f.error), f.error);
    SequenceDecodedMedia result; int calls = 0;
    if (!probeSequenceMedia(snapshot, f.worker, f.cancelled, &result, &f.error, 120000,
        [&](int done, int total) { require(done == 1 && total == 1, "source not deduplicated"); ++calls; })) require(false, f.error);
    require(calls == 1 && result.sources.size() == 1 && result.sources[0].probe.revisionId == f.actual.revisionId
        && result.contextDigest == snapshot.plan().contextDigest, "snapshot/worker/source identity not linked");
    auto previous = result;
    auto reject = [&](ProjectDraft draft, const QString& contains) {
        SequenceAssetSnapshot bad; require(bad.prepare(f.project, draft, f.version(), f.cancelled, &f.error), f.error);
        require(!probeSequenceMedia(bad, f.worker, f.cancelled, &result, &f.error) && f.error.contains(contains)
            && result.contextDigest == previous.contextDigest && result.sources[0].probe.revisionId == previous.sources[0].probe.revisionId,
            "mismatched source was accepted or partial result published: " + f.error);
    };
    auto draft = f.draft;
    for (auto& clip : draft.editSequences[0].audioTracks[0].clips) clip.source.probeRevisionId = id();
    reject(draft, "不同探测修订");
    const auto oldRevision = id();
    for (auto& clip : draft.editSequences[0].audioTracks[0].clips) clip.source.probeRevisionId = oldRevision;
    reject(draft, "探测修订已变化");
    draft = f.draft;
    for (auto& clip : draft.editSequences[0].audioTracks[0].clips) clip.sourceSampleCount++;
    reject(draft, "实际采样范围");
    f.cancelled = true;
    require(!probeSequenceMedia(snapshot, f.worker, f.cancelled, &result, &f.error), "cancelled sequence accepted");
    f.cancelled = false;
    const auto source = QDir(f.root.path()).filePath(f.asset.relativePath); const auto original = read(source);
    auto altered = original; altered[altered.size() - 1] = altered.back() ^ 1;
    require(!probeSequenceMedia(snapshot, f.worker, f.cancelled, &result, &f.error, 120000,
        [&](int, int) { write(source, altered); }), "original edit after snapshot accepted");
    write(source, original);
    require(probeSequenceMedia(snapshot, f.worker, f.cancelled, &result, &f.error), f.error);
    require(read(source) == original, "source modified");
    std::cout << "PASS immutable snapshot to real worker decode, duplicate clips, revision/sample mismatch, cancellation, source changed after decode and retry\n";
}
void protocol(Fixture& f)
{
    QString error; auto result = f.actual; const auto expected = decodedProbeJson(result);
    const auto path = QDir(f.root.path()).filePath(f.asset.relativePath);
    require(!probeMediaInWorker(f.root.filePath("absent.exe"), request(path), f.cancelled, &result, &error)
        && decodedProbeJson(result) == expected, "missing component mutated result");
    auto json = expected; json["streamIndex"] = 0.5;
    require(!readDecodedProbe(json, &result, &error) && decodedProbeJson(result) == expected, "fractional stream accepted");
    json = expected; json["sampleCount"] = f.actual.sampleCount + 1;
    require(!readDecodedProbe(json, &result, &error), "changed receipt accepted without matching revision");
    json = expected; json["unknown"] = true;
    require(!readDecodedProbe(json, &result, &error), "unknown receipt field accepted");
    auto changed = f.actual; changed.sampleRate = 999999; changed.revisionId = decodedProbeRevision(changed);
    require(!readDecodedProbe(decodedProbeJson(changed), &result, &error), "out-of-bound receipt accepted");
    require(readDecodedProbe(expected, &result, &error), error);
    // 子测试只模拟进程故障；实际媒体能力由上面的真实 worker 路径验证。
    const auto child = QCoreApplication::applicationFilePath();
    auto req = request(path); req.path += ".hang"; req.timeoutMilliseconds = 300;
    QElapsedTimer clock; clock.start();
    require(!probeMediaInWorker(child, req, f.cancelled, &result, &error) && error.contains("超时")
        && clock.elapsed() < 3000 && decodedProbeJson(result) == expected, "hung worker not bounded");
    req.timeoutMilliseconds = 120000;
    std::thread cancel([&] { QThread::msleep(150); f.cancelled = true; });
    const bool cancelledResult = probeMediaInWorker(child, req, f.cancelled, &result, &error);
    cancel.join(); f.cancelled = false;
    require(!cancelledResult && error.contains("取消") && decodedProbeJson(result) == expected, "worker cancellation failed");
    req.path = path + ".flood";
    require(!probeMediaInWorker(child, req, f.cancelled, &result, &error) && error.contains("上限"), "flooded response accepted");
    req.path = path + ".broken";
    require(!probeMediaInWorker(child, req, f.cancelled, &result, &error), "broken response accepted");
    require(probeMediaInWorker(f.worker, request(path), f.cancelled, &result, &error)
        && decodedProbeJson(result) == expected, "retry after worker fault differs");
    std::cout << "PASS strict receipts, missing worker, process deadline/cancel, oversized/broken response, retry without FFmpeg in parent PATH\n";
}
void videoSequence(Fixture& f)
{
    const auto path = f.root.filePath("picture.mp4");
    QProcess encoder;
    encoder.start(f.ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "testsrc2=size=96x64:rate=25:duration=1",
        "-c:v", "mpeg4", "-bf", "2", "-threads", "2", path});
    require(encoder.waitForStarted(5000) && encoder.waitForFinished(30000) && encoder.exitCode() == 0,
        QString::fromUtf8(encoder.readAllStandardError()));
    MediaAssetDraft video;
    require(storeShotMediaAsset(f.root.path(), path, "video", &video, &f.error), f.error);
    DecodedStreamProbe actual;
    require(probeMediaInWorker(f.worker, request(QDir(f.root.path()).filePath(video.relativePath)), f.cancelled, &actual, &f.error), f.error);
    require(actual.frameCount == 25 && actual.constantFrameRate, "actual picture timing wrong");
    auto draft = f.draft; draft.mediaAssets.append(video);
    SequenceVideoClip clip; clip.id = id(); clip.source = {video.id, video.sha256, actual.revisionId, 0};
    clip.sourceFrameCount = actual.frameCount; clip.sourceIn = 2; clip.sourceOut = 24; clip.startFrame = 3;
    draft.editSequences[0].videoTracks.append({id(), "Picture", true, {clip}});
    SequenceAssetSnapshot snapshot;
    require(snapshot.prepare(f.project, draft, f.version(), f.cancelled, &f.error), f.error);
    SequenceDecodedMedia result;
    require(probeSequenceMedia(snapshot, f.worker, f.cancelled, &result, &f.error) && result.sources.size() == 2, f.error);
    const auto originalDigest = result.contextDigest;
    draft.editSequences[0].videoTracks[0].visible = false;
    draft.editSequences[0].videoTracks[0].clips[0].sourceFrameCount++;
    SequenceAssetSnapshot mismatched;
    require(mismatched.prepare(f.project, draft, f.version(), f.cancelled, &f.error), f.error);
    require(!probeSequenceMedia(mismatched, f.worker, f.cancelled, &result, &f.error) && f.error.contains("实际帧数")
        && result.contextDigest == originalDigest, "hidden video mismatch skipped or partial plan published");
    std::cout << "PASS actual video+audio sequence, reordered source frame ranges and hidden-track mismatch rejection\n";
}
void cleanup()
{
    QTemporaryDir root; QString path;
    {
        platform::MediaTemporaryDirectory directory("media-probe", root.path());
        require(directory.isValid(), "probe temp invalid"); path = directory.path();
        write(directory.filePath("request.json"), "{}");
        require(directory.filePath("arbitrary.bin").isEmpty(), "unregistered payload permitted");
        std::atomic_bool cancelled{false}; const auto result = platform::cleanupMediaTemporaryDirectories(root.path(), cancelled);
        require(result.active == 1 && result.removed == 0, "active request removed");
    }
    require(!QFile::exists(path), "request temp not cleaned");
    std::cout << "PASS registered request ownership, active task lock and cleanup\n";
}
void audioCache(Fixture& f)
{
    const auto compressed = f.root.filePath("voice.m4a"); QProcess encoder;
    encoder.start(f.ffmpeg, {"-nostdin", "-v", "error", "-y", "-f", "lavfi", "-i", "sine=frequency=997:sample_rate=44100:duration=0.7",
        "-ac", "2", "-c:a", "aac", compressed});
    require(encoder.waitForStarted(5000) && encoder.waitForFinished(30000) && encoder.exitCode() == 0, "create compressed fixture");
    const auto req = request(compressed); DecodedStreamProbe actual;
    require(probeMediaInWorker(f.worker, req, f.cancelled, &actual, &f.error), f.error);
    QString cachePath;
    {
        DecodedWaveSnapshot cache;
        if (!cache.prepare(f.worker, req, actual, f.cancelled, &f.error)) require(false, f.error);
        cachePath = cache.path();
        require(cache.isPrepared() && cache.format().sampleRate == 44100 && cache.format().frameCount == actual.sampleCount
            && cache.format().floatingPoint && cache.source().revisionId == actual.revisionId, "cache changed source sample coordinates");
        encoder.start(f.ffmpeg, {"-nostdin", "-v", "error", "-y", "-i", compressed, "-map", "0:0", "-f", "f32le", f.root.filePath("reference.raw")});
        require(encoder.waitForStarted(5000) && encoder.waitForFinished(30000) && encoder.exitCode() == 0, "independent float decode");
        const auto reference = read(f.root.filePath("reference.raw"));
        require(read(cachePath).mid(44) == reference, "worker cache differs from independent native-rate decode");
        QByteArray clip;
        for (const auto first : {qint64(17), actual.sampleCount - 83, qint64(998)}) {
            require(readWaveAudioFrames(cachePath, cache.format(), first, first + 31, &clip, &f.error), f.error);
            require(clip == reference.mid(first * 8, 31 * 8), "source sample range shifted in decoded cache");
        }
        require(!cache.prepare(f.worker, req, actual, f.cancelled, &f.error) && cache.path() == cachePath, "prepared cache rebound");
    }
    require(!QFile::exists(cachePath), "decoded cache not cleaned");
    DecodedWaveSnapshot failed;
    require(!failed.prepare(f.worker, req, actual, f.cancelled, &f.error, 45) && !failed.isPrepared(), "oversized cache partially published");
    auto stale = actual; stale.sampleCount++; stale.revisionId = decodedProbeRevision(stale);
    require(!failed.prepare(f.worker, req, stale, f.cancelled, &f.error) && !failed.isPrepared(), "stale source count published");
    f.cancelled = true;
    require(!failed.prepare(f.worker, req, actual, f.cancelled, &f.error) && !failed.isPrepared(), "cancelled cache published");
    f.cancelled = false;
    require(failed.prepare(f.worker, req, actual, f.cancelled, &f.error), f.error);
    require(request(compressed).sha256 == req.sha256, "compressed original modified");
    std::cout << "PASS worker-owned native-rate AAC cache, exact source sample slicing, byte limits, stale counts, cancel/retry and destruction\n";
}
int fakeChild(const QString& requestPath)
{
    const auto request = QJsonDocument::fromJson(read(requestPath)).object(); const auto path = request["path"].toString();
    if (path.endsWith(".hang")) { QThread::msleep(15000); return 1; }
    QFile output; if (!output.open(stdout, QIODevice::WriteOnly)) return 2;
    output.write(path.endsWith(".flood") ? QByteArray(65536, 'x') : QByteArray("broken")); output.flush(); return 0;
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try {
        if (application.arguments().size() == 2) return fakeChild(application.arguments()[1]);
        require(application.arguments().size() == 3, "ffmpeg and worker required");
        Fixture fixture(application.arguments()[2], application.arguments()[1]);
        integrated(fixture); protocol(fixture); videoSequence(fixture); audioCache(fixture); cleanup(); return 0;
    } catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
