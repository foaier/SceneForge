#include "../src/media/sequencepicturesnapshot.h"
#include "../src/media/sequencemixsnapshot.h"
#include "../src/media/videoproxyworkflow.h"
#include "../src/project/shotmediaasset.h"
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <iterator>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), file.errorString()); }
void run(const QString& probeWorker, const QString& pictureWorker, const QString& mixWorker, const QString& encoder, int width, int height)
{
    QTemporaryDir fixture; require(fixture.isValid(), "temporary directory");
    constexpr int frames = 12; QByteArray raw;
    for (int frame = 0; frame < frames; ++frame) {
        QByteArray pixels(width * height * 3 / 2, char(128));
        for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x)
            pixels[y * width + x] = char(30 + frame * 12 + (x < width / 2 ? 0 : 30) + (x >= 200 && x < 230 && x % 2 ? 80 : 0));
        raw += pixels;
    }
    const auto input = fixture.filePath("source.mkv"), rawPath = fixture.filePath("source.yuv"); write(rawPath, raw);
    QProcess process; process.start(encoder, {"-nostdin", "-v", "error", "-f", "lavfi", "-i", "sine=frequency=700:sample_rate=48000",
        "-f", "rawvideo", "-pixel_format", "yuv420p", "-video_size", QString("%1x%2").arg(width).arg(height), "-framerate", "30000/1001", "-i", rawPath,
        "-map", "0:a", "-map", "1:v", "-shortest", "-c:a", "pcm_s16le",
        "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
        "-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p", "-color_range", "tv", "-colorspace", "bt709",
        "-color_primaries", "bt709", "-color_trc", "bt709", "-chroma_sample_location", "left", "-threads", "2", input});
    require(process.waitForFinished(30000) && process.exitCode() == 0, QString::fromUtf8(process.readAllStandardError()));
    project::ProjectInfo info; info.id = id(); info.path = fixture.path(); project::ProjectDraft draft; QString error;
    project::EpisodeDraft episode; episode.id = id(); draft.episodes = {episode};
    project::MediaAssetDraft asset; require(project::storeShotMediaAsset(info.path, input, "video", &asset, &error), error); draft.mediaAssets = {asset};
    std::atomic_bool cancelled{false}; media::VideoProxyReview review;
    require(media::inspectVideoProxy(info.path, asset, probeWorker, -1, 320, cancelled, &review, &error), error);
    require(review.source.frameRate == media::FrameRate{30000, 1001} && review.source.streamIndex == 1, "source exact rate or selected stream");
    project::EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
    sequence.episodeId = episode.id; sequence.name = "Proxy clip"; sequence.language = "中文";
    sequence.width = 320; sequence.height = 180; sequence.frameRate = {50, 1};
    project::SequenceVideoClip clip; clip.id = id(); clip.source = {asset.id, asset.sha256, review.source.revisionId, review.source.streamIndex};
    clip.sourceRate = review.source.frameRate; clip.sourceFrameCount = frames; clip.sourceIn = 2; clip.sourceOut = 9; clip.startFrame = 3;
    sequence.videoTracks = {{id(), "Video", true, {clip}}};
    media::DecodedStreamProbe audioProbe;
    require(media::probeMediaInWorker(probeWorker, {input, asset.sha256, asset.fileSize, 0}, cancelled, &audioProbe, &error), error);
    project::SequenceAudioClip audio; audio.id = id(); audio.source = {asset.id, asset.sha256, audioProbe.revisionId, 0};
    audio.sourceSampleRate = audioProbe.sampleRate; audio.sourceSampleCount = audioProbe.sampleCount;
    audio.sourceIn = 2000; audio.sourceOut = 16000; audio.startSample = 2880;
    sequence.audioTracks = {{id(), "Sound", false, {audio}}}; draft.editSequences = {sequence};
    media::SequencePreparationLimits limits; limits.useVideoProxies = true;
    media::SequenceMediaSession absent;
    require(!absent.prepare(info, draft, sequence.versionId, probeWorker, cancelled, &error, limits) && !absent.isPrepared(), "missing proxy silently fell back");
    media::VideoProxyRecord record;
    require(media::generateReviewedVideoProxy(info.path, asset, probeWorker, review, cancelled, &record, &error), error);
    const auto prepare = [&](bool proxy) {
        auto session = std::make_shared<media::SequenceMediaSession>(); limits.useVideoProxies = proxy;
        require(session->prepare(info, draft, sequence.versionId, probeWorker, cancelled, &error, limits), error); return session;
    };
    auto original = prepare(false), proxy = prepare(true);
    require(original->videoProxyBytes() == 0 && proxy->videoProxyBytes() == record.proxy.fileSize, "source mode not applied");
    if (width == 646) {
        auto bounded = limits;
        bounded.maximumTemporaryBytes = asset.fileSize + original->audioBytes() + record.proxy.fileSize - 1;
        media::SequenceMediaSession tooSmall;
        require(!tooSmall.prepare(info, draft, sequence.versionId, probeWorker, cancelled, &error, bounded)
            && !tooSmall.isPrepared(), "combined original/audio/proxy budget was exceeded");
        ++bounded.maximumTemporaryBytes;
        media::SequenceMediaSession exact;
        require(exact.prepare(info, draft, sequence.versionId, probeWorker, cancelled, &error, bounded)
            && exact.videoProxyBytes() == record.proxy.fileSize, "exact combined temporary budget rejected: " + error);
    }
    media::SequenceRenderSnapshot sourceSnapshot, proxySnapshot;
    require(media::makeSequenceRenderSnapshot(*original, &sourceSnapshot, &error)
        && media::makeSequenceRenderSnapshot(*proxy, &proxySnapshot, &error), error);
    const auto video = std::find_if(proxySnapshot.sources.cbegin(), proxySnapshot.sources.cend(), [](const auto& item) { return item.probe.streamIndex == 1; });
    require(video != proxySnapshot.sources.cend(), "selected video missing");
    const auto videoIndex = std::distance(proxySnapshot.sources.cbegin(), video);
    require(!media::findSequenceRenderSource(sourceSnapshot, asset.id, 1)->proxy && video->proxy
        && video->probe.revisionId == review.source.revisionId && video->probe.streamIndex == 1
        && video->proxy->record.proxy.streamIndex == 0, "proxy replaced original clip identity or selected the wrong stream");
    QByteArray encoded; media::SequenceRenderSnapshot decoded;
    require(media::encodeSequenceRenderSnapshot(proxySnapshot, &encoded, &error)
        && QJsonDocument::fromJson(encoded).object()["formatVersion"] == QJsonValue(4)
        && media::decodeSequenceRenderSnapshot(encoded, &decoded, &error), error);
    auto invalid = proxySnapshot; invalid.sources[videoIndex].proxy->record.assetId = id();
    require(!media::validateSequenceRenderSnapshot(invalid, &error), "proxy foreign asset identity allowed");
    invalid = proxySnapshot; invalid.sources[videoIndex].proxy->path = media::storedVideoProxyPath(media::projectVideoProxyRoot(info.path), record);
    require(!media::validateSequenceRenderSnapshot(invalid, &error), "renderer allowed persistent proxy path");
    media::SequencePictureRequest sourceRequest{sourceSnapshot, 0, 15}, proxyRequest{proxySnapshot, 0, 15};
    const QByteArray renderer(32, 'r');
    require(media::sequencePictureCacheKey(sourceRequest, renderer) != media::sequencePictureCacheKey(proxyRequest, renderer), "original and proxy shared frame cache");
    auto secondProxy = prepare(true); media::SequenceRenderSnapshot secondSnapshot;
    require(media::makeSequenceRenderSnapshot(*secondProxy, &secondSnapshot, &error), error);
    media::SequencePictureRequest secondRequest{secondSnapshot, 0, 15};
    require(media::sequencePictureCacheKey(secondRequest, renderer) == media::sequencePictureCacheKey(proxyRequest, renderer), "private task path changed proxy cache identity");
    media::SequencePictureSnapshot originalPicture, proxyPicture;
    require(originalPicture.prepare(pictureWorker, original, 0, 15, cancelled, &error)
        && proxyPicture.prepare(pictureWorker, proxy, 0, 15, cancelled, &error), error);
    bool different = false;
    for (int position = 14; position >= 0; --position) {
        media::SequenceVideoFrame a, b;
        require(originalPicture.readFrame(position, cancelled, &a, &error) && proxyPicture.readFrame(position, cancelled, &b, &error), error);
        require(a.position == b.position && a.width == b.width && a.height == b.height, "proxy changed timeline frame or display geometry");
        different = different || a.rgba64 != b.rgba64;
        double expected = 0;
        if (position >= 3) {
            const int native = std::min(8, 2 + (position - 3) * 30000 / (50 * 1001));
            const double linear = std::pow((30 + native * 12 - 16) / 219., 2.4);
            expected = linear <= .0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1 / 2.4) - .055;
        }
        const int reference = int(std::lround(expected * 65535));
        for (const auto* frame : {&a, &b}) for (int channel = 0; channel < 3; ++channel)
            require(std::abs(int(qFromLittleEndian<quint16>(frame->rgba64.constData() + (90 * 320 + 80) * 8 + channel * 2)) - reference) <= 3,
                "actual original/proxy frame did not match independent native-frame sample: " + QString::number(position));
    }
    require(different, "proxy rendering ignored reduced source detail");
    media::SequenceMixSnapshot originalMix, proxyMix;
    require(originalMix.prepare(mixWorker, original, 0, 14400, cancelled, &error)
        && proxyMix.prepare(mixWorker, proxy, 0, 14400, cancelled, &error)
        && read(originalMix.path()) == read(proxyMix.path()), error);
    const auto pcm = read(originalMix.path());
    require(originalMix.format().dataOffset == 0 && pcm.size() == 14400 * originalMix.format().frameBytes,
        "raw preview PCM extent differs from requested samples");
    const auto soundStart = 2880 * originalMix.format().frameBytes;
    require(std::all_of(pcm.cbegin(), pcm.cbegin() + soundStart, [](char value) { return value == 0; })
        && std::any_of(pcm.cbegin() + soundStart, pcm.cend(), [](char value) { return value != 0; }), "PCM comparison lacked actual positioned sound");
    const auto root = media::projectVideoProxyRoot(info.path), payload = media::storedVideoProxyPath(root, record); const auto payloadBytes = read(payload);
    write(payload, "damaged");
    require(!proxy->verifySources(cancelled, &error) && original->verifySources(cancelled, &error), "proxy corruption not isolated from original mode");
    auto fallback = prepare(false); require(fallback->videoProxyBytes() == 0, "original mode read broken proxy");
    write(payload, payloadBytes);
    require(proxy->verifySources(cancelled, &error), error);
    const auto sourcePath = QDir(info.path).filePath(asset.relativePath); const auto originalBytes = read(sourcePath);
    write(sourcePath, "missing original content");
    require(!proxy->verifySources(cancelled, &error), "proxy hid changed original"); write(sourcePath, originalBytes);
    require(read(input) == originalBytes, "source original modified");
    std::cout << "PASS " << width << 'x' << height << " proxy/original frames, precise mapping, protocol/cache isolation, non-silent PCM and corrupt-proxy original fallback\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc, argv);
    try { require(application.arguments().size() == 5, "expected probe, picture, mix and encoder");
        run(application.arguments()[1], application.arguments()[2], application.arguments()[3], application.arguments()[4], 646, 362);
        run(application.arguments()[1], application.arguments()[2], application.arguments()[3], application.arguments()[4], 4096, 2160); return 0; }
    catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
}
