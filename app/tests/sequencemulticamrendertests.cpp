#include "../src/media/sequencepicturesnapshot.h"
#include "../src/media/sequencemixsnapshot.h"
#include "../src/media/sequencemulticamview.h"
#include "../src/media/sequencepreviewjob.h"
#include "../src/media/videoproxyworkflow.h"
#include "../src/project/sequencemulticamplan.h"
#include "../src/project/sequencesyncplan.h"
#include "../src/project/shotmediaasset.h"
#include <QCoreApplication>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QProcess>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(), file.errorString()); }
void encode(const QString& encoder, const QStringList& arguments)
{
    QProcess process; process.start(encoder, QStringList{"-nostdin", "-v", "error"} + arguments);
    require(process.waitForFinished(30000) && process.exitStatus() == QProcess::NormalExit && process.exitCode() == 0,
        QString::fromUtf8(process.readAllStandardError()));
}
int pixel(const media::SequenceVideoFrame& frame, int x, int y, int channel = 0)
{ return qFromLittleEndian<quint16>(frame.rgba64.constData() + (qsizetype(y) * frame.width + x) * 8 + channel * 2); }
void planBounds()
{
    project::EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
    sequence.episodeId = id(); sequence.name = "极窄画幅"; sequence.language = "中文"; sequence.frameRate = {25, 1};
    sequence.width = 8192; sequence.height = 16; QStringList cameras;
    for (int index = 0; index < 5; ++index) {
        project::SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
        clip.sourceRate = {25, 1}; clip.sourceFrameCount = 30; clip.sourceOut = 30;
        cameras.append(clip.id); sequence.videoTracks.append({id(), QString::number(index), true, {clip}});
    }
    project::SequenceAudioClip audio; audio.id = id(); audio.source = {id(), QString(64, 'b'), id(), 0};
    audio.sourceSampleCount = audio.sourceOut = 48000; sequence.audioTracks = {{id(), "参照", false, {audio}}};
    project::SequenceSyncPlan sync; project::SequenceMulticamPlan group; QString error;
    require(project::planSequenceSynchronization(sequence, {"create", {}, "同步", audio.id, cameras + QStringList{audio.id}}, &sync, &error), error);
    require(project::planSequenceMulticam(sync.sequence, {"create", {}, "多机位", sync.sequence.syncGroups[0].id, audio.id, cameras, {}}, &group, &error), error);
    for (const auto size : {QSize(8192, 16), QSize(16, 8192)}) {
        auto candidate = group.sequence; candidate.width = size.width(); candidate.height = size.height();
        media::SequencePreviewPlan unchanged; unchanged.firstFrame = 777;
        require(!media::makeSequencePreviewPlan(candidate, 0, 1, 320, &unchanged, &error, candidate.multicamGroups[0].id)
            && unchanged.firstFrame == 777 && error.contains(QStringLiteral("机位")), "undersized grid was not rejected before preparation");
        require(media::makeSequencePreviewPlan(candidate, 0, 1, 1280, &unchanged, &error, candidate.multicamGroups[0].id), error);
        require(media::makeSequencePreviewPlan(candidate, 0, 1, 320, &unchanged, &error), "ordinary thin-frame preview changed");
        candidate.videoTracks[0].clips[0].effects = {project::defaultSequenceVideoEffect("transform", 30, id())};
        // 三列两行的格子不对称：横向效果画布为 426×0，纵向仍为 1×640。
        if (size.width() > size.height()) {
            unchanged.firstFrame = 777;
            require(!media::makeSequencePreviewPlan(candidate, 0, 1, 1280, &unchanged, &error, candidate.multicamGroups[0].id)
                && unchanged.firstFrame == 777 && error.contains(QStringLiteral("效果画幅")), "zero-size effect canvas allowed by multicamera preflight");
            candidate.videoTracks[0].clips[0].effects[0].enabled = false;
            require(media::makeSequencePreviewPlan(candidate, 0, 1, 1280, &unchanged, &error, candidate.multicamGroups[0].id), error);
        } else require(media::makeSequencePreviewPlan(candidate, 0, 1, 1280, &unchanged, &error, candidate.multicamGroups[0].id), error);
    }
    std::cout << "PASS portrait/landscape grid bounds reject before preparation, preserve failed output, and allow larger or ordinary previews\n";
}
struct Fixture {
    QTemporaryDir root;
    project::ProjectInfo info;
    project::ProjectDraft draft;
    QList<media::FrameRate> rates{{24000, 1001}, {30000, 1001}, {25, 1}, {50, 1}, {60000, 1001}};
    QString probe, picture, mix, encoder, error;
    std::atomic_bool cancelled{false};
    Fixture(const QStringList& args, bool fractionalLast) : probe(args[1]), picture(args[2]), mix(args[3]), encoder(args[4])
    {
        if (!fractionalLast) rates[4] = {60, 1};
        require(root.isValid(), "temporary directory"); info.id = id(); info.path = root.path();
        project::EpisodeDraft episode; episode.id = id(); draft.episodes = {episode};
        project::EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
        sequence.episodeId = episode.id; sequence.name = "五个实际机位"; sequence.language = "中文";
        sequence.width = 320; sequence.height = 180; sequence.frameRate = {50, 1}; QStringList cameras;
        for (int index = 0; index < 5; ++index) {
            QByteArray raw;
            for (int frame = 0; frame < 40; ++frame) {
                QByteArray pixels(160 * 90 * 3 / 2, char(128));
                std::fill_n(pixels.begin(), 160 * 90, char(22 + index * 20 + frame * 2)); raw += pixels;
            }
            const auto rawPath = root.filePath(QString("camera%1.yuv").arg(index)); write(rawPath, raw);
            // 当前 FFmpeg 的 Matroska 探测不能保留精确 59.94；该机位使用 MP4，不修改或取整探测事实。
            const auto path = root.filePath(QString("camera%1.").arg(index) + (index == 4 ? "mp4" : "mkv"));
            QStringList arguments{"-f", "rawvideo", "-pixel_format", "yuv420p", "-video_size", "160x90", "-framerate",
                QString("%1/%2").arg(rates[index].numerator).arg(rates[index].denominator), "-i", rawPath,
                "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
                "-color_range", "tv", "-colorspace", "bt709", "-color_primaries", "bt709",
                "-color_trc", "bt709", "-chroma_sample_location", "left", "-threads", "2"};
            arguments += index == 4 ? QStringList{"-c:v", "mpeg4", "-q:v", "1", "-bf", "0", "-g", "1"}
                : QStringList{"-c:v", "ffv1", "-level", "3"};
            arguments.append(path); encode(encoder, arguments);
            project::MediaAssetDraft asset;
            require(project::storeShotMediaAsset(info.path, path, "video", &asset, &error), error); draft.mediaAssets.append(asset);
            media::DecodedStreamProbe source;
            require(media::probeMediaInWorker(probe, {path, asset.sha256, asset.fileSize, 0}, cancelled, &source, &error), error);
            require(source.frameRate == rates[index] && source.frameCount == 40,
                QString("camera %1 actual rate %2/%3, frames %4").arg(index).arg(source.frameRate.numerator)
                    .arg(source.frameRate.denominator).arg(source.frameCount));
            project::SequenceVideoClip clip; clip.id = id(); clip.source = {asset.id, asset.sha256, source.revisionId, source.streamIndex};
            clip.sourceRate = source.frameRate; clip.sourceFrameCount = source.frameCount;
            clip.sourceIn = 1 + index; clip.sourceOut = 35; clip.startFrame = 2 + index;
            cameras.append(clip.id); sequence.videoTracks.append({id(), QString::number(index + 1), index == 0, {clip}});
        }
        const auto path = root.filePath("reference.wav");
        encode(encoder, {"-f", "lavfi", "-i", "sine=frequency=523:sample_rate=48000:duration=1", "-c:a", "pcm_s16le", path});
        project::MediaAssetDraft asset;
        require(project::storeShotMediaAsset(info.path, path, "audio", &asset, &error), error); draft.mediaAssets.append(asset);
        media::DecodedStreamProbe source;
        require(media::probeMediaInWorker(probe, {path, asset.sha256, asset.fileSize, 0}, cancelled, &source, &error), error);
        project::SequenceAudioClip audio; audio.id = id(); audio.source = {asset.id, asset.sha256, source.revisionId, source.streamIndex};
        audio.sourceSampleRate = source.sampleRate; audio.sourceSampleCount = source.sampleCount;
        audio.sourceIn = 1000; audio.sourceOut = 45000; audio.startSample = 1700; audio.muted = true;
        auto other = audio; other.id = id(); other.muted = false; other.sourceIn = 2000; other.gainDb = -3;
        sequence.audioTracks = {{id(), "参考声音（保存为静音）", true, {audio}}, {id(), "其他声音", false, {other}}};
        project::SequenceSyncPlan sync;
        require(project::planSequenceSynchronization(sequence, {"create", {}, "同步基准", audio.id, cameras + QStringList{audio.id}}, &sync, &error), error);
        project::SequenceMulticamPlan plan;
        require(project::planSequenceMulticam(sync.sequence, {"create", {}, "五机位", sync.sequence.syncGroups[0].id, audio.id, cameras, {}}, &plan, &error), error);
        sequence = plan.sequence;
        require(project::planSequenceMulticam(sequence, {"select", sequence.multicamGroups[0].id, {}, {}, {}, {}, cameras[4], 10, 15}, &plan, &error), error);
        sequence = plan.sequence;
        require(project::planSequenceMulticam(sequence, {"select", sequence.multicamGroups[0].id, {}, {}, {}, {}, cameras[2], 14, 18}, &plan, &error), error);
        draft.editSequences = {plan.sequence};
    }
    auto session(bool proxy = false) {
        auto result = std::make_shared<media::SequenceMediaSession>(); media::SequencePreparationLimits limits; limits.useVideoProxies = proxy;
        require(result->prepare(info, draft, draft.editSequences[0].versionId, probe, cancelled, &error, limits), error); return result;
    }
};
void uhdFiveCameraRender(const QStringList& args)
{
    QTemporaryDir root;
    require(root.isValid(), "UHD multicamera temporary directory");
    project::ProjectInfo info; info.id = id(); info.path = root.path();
    project::ProjectDraft draft; project::EpisodeDraft episode; episode.id = id(); draft.episodes = {episode};
    project::EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
    sequence.episodeId = episode.id; sequence.name = "UHD 五机位负载"; sequence.language = "中文";
    sequence.width = 1920; sequence.height = 1080; sequence.frameRate = {25, 1};
    std::atomic_bool cancelled{false}; QString error; QStringList cameras;
    qint64 totalSourceBytes = 0;
    for (int index = 0; index < 5; ++index) {
        const auto path = root.filePath(QString("uhd-camera-%1.mkv").arg(index));
        const QString filter = QString("hue=h=%1,setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709")
            .arg(index * 43);
        encode(args[4], {"-f", "lavfi", "-i", "testsrc2=size=3840x2160:rate=25:duration=0.16",
            "-vf", filter, "-frames:v", "4", "-an", "-c:v", "ffv1", "-level", "3", "-pix_fmt", "yuv420p",
            "-color_primaries", "bt709", "-color_trc", "bt709", "-colorspace", "bt709", "-color_range", "tv",
            "-chroma_sample_location", "left", "-threads", "2", path});
        project::MediaAssetDraft asset;
        require(project::storeShotMediaAsset(info.path, path, "video", &asset, &error), error);
        totalSourceBytes += asset.fileSize; draft.mediaAssets.append(asset);
        media::DecodedStreamProbe source;
        require(media::probeMediaInWorker(args[1], {path, asset.sha256, asset.fileSize, 0}, cancelled, &source, &error), error);
        require(source.width == 3840 && source.height == 2160 && source.frameRate == media::FrameRate{25, 1}
            && source.frameCount == 4, QString("UHD input %1 probe mismatch: %2x%3, %4/%5, %6 frames")
                .arg(index).arg(source.width).arg(source.height).arg(source.frameRate.numerator)
                .arg(source.frameRate.denominator).arg(source.frameCount));
        project::SequenceVideoClip clip; clip.id = id(); clip.source = {asset.id, asset.sha256, source.revisionId, source.streamIndex};
        clip.sourceRate = source.frameRate; clip.sourceFrameCount = source.frameCount; clip.sourceOut = 4;
        cameras.append(clip.id); sequence.videoTracks.append({id(), QString("UHD 机位 %1").arg(index + 1), true, {clip}});
    }
    const auto audioPath = root.filePath("uhd-reference.wav");
    encode(args[4], {"-f", "lavfi", "-i", "sine=frequency=523:sample_rate=48000:duration=0.16", "-c:a", "pcm_s16le", audioPath});
    project::MediaAssetDraft audioAsset;
    require(project::storeShotMediaAsset(info.path, audioPath, "audio", &audioAsset, &error), error);
    draft.mediaAssets.append(audioAsset);
    media::DecodedStreamProbe audioSource;
    require(media::probeMediaInWorker(args[1], {audioPath, audioAsset.sha256, audioAsset.fileSize, 0}, cancelled, &audioSource, &error), error);
    project::SequenceAudioClip audio; audio.id = id(); audio.source = {audioAsset.id, audioAsset.sha256, audioSource.revisionId, audioSource.streamIndex};
    audio.sourceSampleRate = audioSource.sampleRate; audio.sourceSampleCount = audio.sourceOut = audioSource.sampleCount;
    sequence.audioTracks = {{id(), "UHD 同步参考声音", false, {audio}}};
    project::SequenceSyncPlan syncPlan;
    require(project::planSequenceSynchronization(sequence, {"create", {}, "UHD 同步", audio.id, cameras + QStringList{audio.id}}, &syncPlan, &error), error);
    project::SequenceMulticamPlan multicamPlan;
    require(project::planSequenceMulticam(syncPlan.sequence,
        {"create", {}, "UHD 五机位", syncPlan.sequence.syncGroups[0].id, audio.id, cameras, {}}, &multicamPlan, &error), error);
    draft.editSequences = {multicamPlan.sequence};

    auto session = std::make_shared<media::SequenceMediaSession>();
    require(session->prepare(info, draft, multicamPlan.sequence.versionId, args[1], cancelled, &error), error);
    media::SequencePreviewPlan previewPlan;
    require(media::makeSequencePreviewPlan(multicamPlan.sequence, 0, 4, 1280, &previewPlan, &error,
        multicamPlan.sequence.multicamGroups[0].id) && previewPlan.firstFrame == 0 && previewPlan.endFrame == 4
        && previewPlan.displaySize == QSize(1280, 720), error);
    media::SequencePictureSnapshot picture;
    QElapsedTimer prepareTimer; prepareTimer.start();
    require(picture.prepare(args[2], session, 0, 4, cancelled, &error, 180000,
        media::maximumSequencePictureBytes, previewPlan.displaySize, {}, multicamPlan.sequence.multicamGroups[0].id), error);
    const qint64 prepareMs = prepareTimer.elapsed();
    QElapsedTimer renderTimer; renderTimer.start();
    for (int frameIndex = 0; frameIndex < 4; ++frameIndex) {
        media::SequenceVideoFrame frame;
        require(picture.readFrame(frameIndex, cancelled, &frame, &error), error);
        require(frame.width == 1280 && frame.height == 720 && frame.rgba64.size() == 1280LL * 720 * 8,
            QString("UHD multicamera output frame geometry invalid at %1: %2x%3, %4 bytes")
                .arg(frameIndex).arg(frame.width).arg(frame.height).arg(frame.rgba64.size()));
        std::array<int, 5> signatures{};
        for (int cameraIndex = 0; cameraIndex < 5; ++cameraIndex) {
            const int centerX = (cameraIndex % 3) * 426 + 213;
            const int centerY = (cameraIndex / 3) * 360 + 180;
            signatures[size_t(cameraIndex)] = pixel(frame, centerX, centerY);
            require(pixel(frame, centerX, centerY, 3) == 65535, QString("UHD camera tile %1 is transparent at frame %2")
                .arg(cameraIndex).arg(frameIndex));
        }
        for (int cameraIndex = 1; cameraIndex < 5; ++cameraIndex)
            require(signatures[size_t(cameraIndex)] != signatures[0], QString("UHD camera tile %1 did not retain its distinct source at frame %2")
                .arg(cameraIndex).arg(frameIndex));
        require(pixel(frame, 1065, 540, 3) == 65535, QString("UHD selected output tile is transparent at frame %1").arg(frameIndex));
    }
    const qint64 renderMs = renderTimer.elapsed();
    require(session->verifySources(cancelled, &error), error);
    std::cout << "PASS five 3840x2160 FFV1 testsrc2 inputs rendered to 1920x1080 multicamera output; 4 frames, "
        << totalSourceBytes << " source bytes, prepare " << prepareMs << " ms, render/read " << renderMs
        << " ms, all camera and output tiles opaque with distinct source pixels\n";
}
void run(Fixture& f)
{
    const auto original = f.draft.editSequences[0]; const auto group = original.multicamGroups[0];
    auto session = f.session(); media::SequenceRenderSnapshot snapshot;
    require(media::makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    media::SequenceMulticamView view;
    require(media::resolveSequenceMulticamView(original, group.id, &view, &f.error) && view.columns == 3 && view.rows == 2, f.error);
    media::SequencePictureRequest request{snapshot, 6, 20}; request.multicamGroupId = group.id;
    QByteArray bytes; media::SequencePictureRequest decoded;
    require(media::encodeSequencePictureRequest(request, &bytes, &f.error) && media::decodeSequencePictureRequest(bytes, &decoded, &f.error)
        && decoded.multicamGroupId == group.id && QJsonDocument::fromJson(bytes).object()["formatVersion"] == QJsonValue(3), f.error);
    const auto encoded = QJsonDocument::fromJson(bytes).object();
    for (const auto& field : {QStringLiteral("multicamGroupId"), QStringLiteral("displayWidth")}) {
        auto bad = encoded; bad.remove(field);
        require(!media::decodeSequencePictureRequest(QJsonDocument(bad).toJson(), &decoded, &f.error), "missing field accepted");
    }
    auto bad = request; bad.multicamGroupId = id(); require(!media::validSequencePictureRange(bad), "missing group accepted");
    bad = request; bad.firstFrame = 5; require(!media::validSequencePictureRange(bad), "outside common range accepted");
    bad = request; ++bad.snapshot.sequence.videoTracks[0].clips[0].startFrame;
    require(!media::validSequencePictureRange(bad), "out-of-sync camera accepted");
    const QByteArray renderer(32, 'r'); const auto key = media::sequencePictureCacheKey(request, renderer);
    bad = request; bad.multicamGroupId.clear();
    require(!key.isEmpty() && key != media::sequencePictureCacheKey(bad, renderer), "ordinary and multicamera cache collision");
    bad = request; std::swap(bad.snapshot.sequence.multicamGroups[0].cameraIds[0], bad.snapshot.sequence.multicamGroups[0].cameraIds[1]);
    require(key != media::sequencePictureCacheKey(bad, renderer), "camera order omitted from cache");
    media::SequencePictureCacheOptions cache{f.root.filePath("cache"), media::sequenceRendererDigest(f.picture, f.cancelled)};
    media::SequencePictureSnapshot picture, cached;
    require(picture.prepare(f.picture, session, 6, 20, f.cancelled, &f.error, 180000, media::maximumSequencePictureBytes, {}, cache, group.id), f.error);
    for (int position = 19; position >= 6; --position) {
        media::SequenceVideoFrame frame;
        require(picture.readFrame(position, f.cancelled, &frame, &f.error), f.error);
        for (int tileIndex = 0; tileIndex < 6; ++tileIndex) {
            const int camera = tileIndex < 5 ? tileIndex : position >= 14 && position < 18 ? 2 : position >= 10 && position < 14 ? 4 : 0;
            const auto rate = f.rates[camera];
            // 独立原生帧公式，不调用产品取样或网格布局计算。
            const int native = 1 + camera + int(qint64(position - 2 - camera) * rate.numerator / (50LL * rate.denominator));
            const double linear = std::pow((22 + camera * 20 + native * 2 - 16) / 219., 2.4);
            const double srgb = linear <= .0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1 / 2.4) - .055;
            const int expected = int(std::lround(srgb * 65535)); const int x = tileIndex % 3 * 106 + 53, y = tileIndex / 3 * 90 + 45;
            for (int channel = 0; channel < 3; ++channel)
                require(std::abs(pixel(frame, x, y, channel) - expected) <= 3,
                    QString("native pixel at frame %1, tile %2: %3 != %4").arg(position).arg(tileIndex).arg(pixel(frame, x, y, channel)).arg(expected));
            require(pixel(frame, x, tileIndex / 3 * 90 + 1) == 0 && pixel(frame, x, y, 3) == 65535, "aspect padding or alpha");
        }
        require(pixel(frame, 319, 89) == 0, "unused grid edge not black");
    }
    require(cached.prepare(f.picture, session, 6, 20, f.cancelled, &f.error, 180000, media::maximumSequencePictureBytes, {}, cache, group.id)
        && cached.cacheState() == "hit" && read(cached.path()) == read(picture.path()), "actual grid cache restore: " + f.error);
    media::SequenceMixSnapshot isolated, normal;
    require(isolated.prepare(f.mix, session, 5760, 19200, f.cancelled, &f.error, 180000, 1024 * 1024, group.id)
        && normal.prepare(f.mix, session, 5760, 19200, f.cancelled, &f.error), f.error);
    const auto pcm = read(isolated.path());
    require(pcm.size() == (19200 - 5760) * isolated.format().frameBytes && pcm != read(normal.path()), "reference isolation ignored or wrong extent");
    // 原始正弦为 16 位 PCM，无增益与重采样；逐采样核对已保存裁点和非整帧起点。
    media::WaveAudioInfo format; const auto wave = f.root.filePath("reference.wav");
    require(media::probeWaveAudio(wave, &format, &f.error), f.error); const auto raw = read(wave);
    for (int sample = 0; sample < 13440; ++sample) {
        const auto expected = qFromLittleEndian<qint16>(raw.constData() + format.dataOffset + (1000 + 5760 - 1700 + sample) * 2);
        for (int channel = 0; channel < isolated.format().channels; ++channel)
            require(std::abs(qFromLittleEndian<qint16>(pcm.constData() + (sample * isolated.format().channels + channel) * 2) - expected) <= 1,
                "reference sound sample no longer aligned");
    }
    media::SequenceMixSnapshot rejected;
    require(!rejected.prepare(f.mix, session, 0, 19200, f.cancelled, &f.error, 180000, 1024 * 1024, group.id), "audio outside common interval accepted");
    f.cancelled.store(true); media::SequencePictureSnapshot stopped;
    require(!stopped.prepare(f.picture, session, 6, 20, f.cancelled, &f.error, 180000, media::maximumSequencePictureBytes, {}, cache, group.id)
        && stopped.path().isEmpty(), "cancelled grid published frames"); f.cancelled.store(false);
    const bool allProxies = f.rates[4].numerator == 60;
    for (int index = 0; index < f.draft.mediaAssets.size(); ++index) {
        const auto& asset = f.draft.mediaAssets[index]; if (asset.mediaType != "video") continue;
        media::VideoProxyReview review; media::VideoProxyRecord record;
        if (index == 4 && !allProxies) {
            require(!media::inspectVideoProxy(f.info.path, asset, f.probe, -1, 320, f.cancelled, &review, &f.error)
                && f.error.contains("60000/1001") && f.error.contains(QStringLiteral("原件")), "unsupported exact rate not explained before proxy generation");
            continue;
        }
        require(media::inspectVideoProxy(f.info.path, asset, f.probe, -1, 320, f.cancelled, &review, &f.error)
            && media::generateReviewedVideoProxy(f.info.path, asset, f.probe, review, f.cancelled, &record, &f.error), f.error);
    }
    media::SequencePictureSnapshot proxy;
    if (allProxies) {
        auto proxySession = f.session(true);
        require(proxy.prepare(f.picture, proxySession, 6, 20, f.cancelled, &f.error, 180000, media::maximumSequencePictureBytes, {}, cache, group.id), f.error);
        require(proxy.cacheState() != "hit" && read(proxy.path()) == read(picture.path()), "five proxy sources changed frame mapping or reused original grid cache");
        media::SequenceMixSnapshot proxyAudio;
        require(proxyAudio.prepare(f.mix, proxySession, 5760, 19200, f.cancelled, &f.error, 180000, 1024 * 1024, group.id)
            && read(proxyAudio.path()) == pcm, "proxy changed reference audio");
    } else {
        media::SequenceMediaSession missing; media::SequencePreparationLimits limits; limits.useVideoProxies = true;
        require(!missing.prepare(f.info, f.draft, original.versionId, f.probe, f.cancelled, &f.error, limits)
            && !missing.isPrepared(), "partial proxy group silently used originals");
    }
    const auto sourcePath = QDir(f.info.path).filePath(f.draft.mediaAssets[3].relativePath);
    const auto saved = read(sourcePath);
    auto damaged = saved; damaged[damaged.size() / 2] ^= 1; write(sourcePath, damaged);
    require(!cached.verifySources(f.cancelled, &f.error) && (!allProxies || !proxy.verifySources(f.cancelled, &f.error)), "same-length source mutation hidden by grid cache/proxy");
    write(sourcePath, saved);
    require(f.draft.editSequences[0] == original && picture.verifySources(f.cancelled, &f.error), "preview changed saved clips/mute state: " + f.error);
    media::SequencePreviewPlan playback;
    require(media::makeSequencePreviewPlan(original, 6, 20, 320, &playback, &f.error, group.id), f.error);
    std::atomic_bool paused{false}; media::PreviewFrameMailbox frames;
    const media::SequencePreviewWorkers workers{f.probe, f.mix, f.picture};
    const auto play = [&](const QString& consent) {
        return media::playSequencePreview(f.info, f.draft, original.versionId, playback, workers, f.cancelled, paused, &frames,
            [](const QString&) {}, cache.root, nullptr, consent);
    };
    auto played = play({});
    if (played.supportConfirmationNeeded) played = play(played.report["compatibility"].toMap()["digest"].toString());
    require(played.success && played.report["multicamGroupId"] == group.id && played.report["playedSamples"] == 13440
        && played.report["playbackCompleted"].toBool() && played.report["duckedClips"] == 0,
        "actual device multicamera playback failed: " + played.error);
    require(frames.state().videoFrame == 19 && !frames.state().image.isNull(), "device clock final frame not published");
    std::cout << "PASS five distinct decoded cameras with rational rates, cuts, native pixels, output tile, exact solo PCM, cache, cancellation, source mutation and actual playback; last rate "
        << f.rates[4].numerator << '/' << f.rates[4].denominator << (allProxies ? "; all five proxies verified\n" : "; unsupported proxy rate explicitly rejected\n");
}
void effectsInOutput(Fixture& f)
{
    const auto saved = f.draft.editSequences; auto& sequence = f.draft.editSequences[0]; const auto group = sequence.multicamGroups[0];
    for (auto& track : sequence.videoTracks) if (track.id == group.outputTrackId) for (auto& clip : track.clips) {
        auto effect = project::defaultSequenceVideoEffect("transform", clip.sourceFrameCount, id());
        effect.parameters["rotation"].value = 90; clip.effects = {effect};
    }
    media::SequencePictureSnapshot grid;
    require(grid.prepare(f.picture, f.session(), 6, 20, f.cancelled, &f.error, 180000, media::maximumSequencePictureBytes, {}, {}, group.id), f.error);
    for (int position : {6, 10, 14, 18}) {
        media::SequenceVideoFrame frame; require(grid.readFrame(position, f.cancelled, &frame, &f.error), f.error);
        const int camera = position >= 14 && position < 18 ? 2 : position >= 10 && position < 14 ? 4 : 0;
        const auto rate = f.rates[camera];
        const int native = 1 + camera + int(qint64(position - 2 - camera) * rate.numerator / (50LL * rate.denominator));
        const double linear = std::pow((22 + camera * 20 + native * 2 - 16) / 219., 2.4);
        const int expected = int(std::lround((linear <= .0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1 / 2.4) - .055) * 65535));
        require(std::abs(pixel(frame, 265, 135) - expected) <= 6, "effect grid lost native selected-frame correspondence");
        require(pixel(frame, 265, 95) == 0 && pixel(frame, 220, 135) == 0 && pixel(frame, 265, 175) == 0,
            "rotated output used tile aspect instead of letterboxed sequence canvas");
        require(pixel(frame, 53, 45) > 0, "output effect modified original camera tile");
    }
    f.draft.editSequences = saved;
    std::cout << "PASS actual multicamera output effects preserve sequence canvas, source frames, cuts and original camera tiles\n";
}
void transitionInOutput(Fixture& f)
{
    const auto saved = f.draft.editSequences; auto& sequence = f.draft.editSequences[0]; const auto group = sequence.multicamGroups[0];
    QString left, right;
    for (const auto& track : sequence.videoTracks) if (track.id == group.outputTrackId) for (const auto& clip : track.clips) {
        if (clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate) == 10) left = clip.id;
        if (clip.startFrame == 10) right = clip.id;
    }
    require(!left.isEmpty() && !right.isEmpty(), "actual output cut missing");
    sequence.videoTransitions = {{id(), "机位叠化", "dissolve", true, left, right,
        media::frameBoundary(1, sequence.frameRate), media::frameBoundary(2, sequence.frameRate)}};
    media::SequencePictureSnapshot grid;
    require(grid.prepare(f.picture, f.session(), 9, 12, f.cancelled, &f.error, 180000, media::maximumSequencePictureBytes, {}, {}, group.id), f.error);
    const auto expected = [&](int camera, int position) {
        const auto rate = f.rates[camera];
        const int native = 1 + camera + int(qint64(position - 2 - camera) * rate.numerator / (50LL * rate.denominator));
        const double linear = std::pow((22 + camera * 20 + native * 2 - 16) / 219., 2.4);
        return (linear <= .0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1 / 2.4) - .055) * 65535;
    };
    for (int position = 9; position < 12; ++position) {
        media::SequenceVideoFrame frame; require(grid.readFrame(position, f.cancelled, &frame, &f.error), f.error);
        const double weight = (position - 9) / 2.;
        const auto value = expected(0, position) * (1 - weight) + expected(4, position) * weight;
        require(std::abs(pixel(frame, 265, 135) - std::lround(value)) <= 4, "multicamera output did not blend actual endpoint samples");
        require(std::abs(pixel(frame, 53, 45) - std::lround(expected(0, position))) <= 3
            && std::abs(pixel(frame, 159, 135) - std::lround(expected(4, position))) <= 3,
            "output transition contaminated original camera tiles");
        require(pixel(frame, 265, 95) == 0, "transition output distorted sequence aspect");
    }
    f.draft.editSequences = saved;
    std::cout << "PASS actual multicamera dissolve, mixed-rate native samples, unchanged camera tiles and output aspect\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        planBounds();
        if (app.arguments().size() == 2 && app.arguments()[1] == "--plans-only") return 0;
        if (app.arguments().size() == 6 && app.arguments()[5] == "--uhd-only") {
            uhdFiveCameraRender(app.arguments()); return 0;
        }
        require(app.arguments().size() == 5, "expected probe/picture/mix/encoder");
        for (const bool fractional : {true, false}) { Fixture fixture(app.arguments(), fractional); run(fixture); if (fractional) { effectsInOutput(fixture); transitionInOutput(fixture); } }
        uhdFiveCameraRender(app.arguments());
        return 0; }
    catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
