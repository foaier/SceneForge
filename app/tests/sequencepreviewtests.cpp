#include "../src/media/sequencepreviewcontroller.h"
#include "../src/media/sequenceframeanalysis.h"
#include "../src/media/sequencesourcecontroller.h"
#include "../src/media/sequencepicturesnapshot.h"
#include "../src/media/videoproxyworkflow.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/sequencesyncpoint.h"
#include "wavefixture.h"
#include <QCoreApplication>
#include <QColorSpace>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QImage>
#include <QJsonObject>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <algorithm>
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
void proxyPlayback(Fixture& f, const SequencePreviewWorkers& workers)
{
    const auto baseline = f.baseline(); const auto history = f.projects.editSequenceHistory(baseline);
    require(f.preview.start(baseline, 0, 5, 320, false, true), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "failed" && !f.preview.frameAvailable() && f.preview.report().empty(), "missing proxy silently played originals");
    ProjectInfo info; ProjectDraft draft; QString error; std::atomic_bool cancelled{false};
    require(f.projects.captureEditSequence(baseline, &info, &draft, &error), error);
    QList<VideoProxyRecord> records;
    for (const auto& asset : draft.mediaAssets) if (asset.mediaType == "video") {
        VideoProxyReview review; VideoProxyRecord record;
        require(inspectVideoProxy(info.path, asset, workers.probe, -1, 320, cancelled, &review, &error)
            && generateReviewedVideoProxy(info.path, asset, workers.probe, review, cancelled, &record, &error), error);
        records.append(record);
    }
    require(f.preview.start(baseline, 0, 5, 320, true, true), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report()["videoSourceMode"] == "proxy"
        && f.preview.report()["videoProxies"].toList().size() == 2 && f.preview.report()["playedSamples"] == 9600,
        "proxy device playback failed: " + f.preview.message());
    const auto frame = f.preview.frames()->state().image;
    require(f.preview.start(baseline, 0, 5, 320, true, true), f.preview.message()); f.preview.cancel(); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "cancelled" && !f.preview.frameAvailable(), "cancelled proxy preview kept picture");
    const auto payload = storedVideoProxyPath(projectVideoProxyRoot(info.path), records[0]); const auto saved = bytes(payload);
    require(QFile::remove(payload), "remove test-owned proxy");
    require(f.preview.start(baseline, 0, 5, 320, true, true), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "failed" && f.preview.report().empty() && !f.preview.frameAvailable(), "proxy frame cache hid missing proxy");
    require(f.preview.start(baseline, 0, 5, 320, true, false), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report()["videoSourceMode"] == "original"
        && f.preview.report()["videoProxies"].toList().isEmpty() && f.preview.frames()->state().image == frame,
        "switch to originals failed or changed corresponding frame: " + f.preview.message());
    QFile restore(payload); require(restore.open(QIODevice::WriteOnly | QIODevice::NewOnly) && restore.write(saved) == saved.size(), "restore test proxy"); restore.close();
    require(f.baseline() == baseline && f.projects.editSequenceHistory(baseline) == history, "preview mode changed edit history");
    std::cout << "PASS actual device proxy playback, cancellation, missing-proxy cache refusal and corresponding original-mode retry\n";
}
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
    sequence.width = 1921; sequence.height = 1080;
    require(makeSequencePreviewPlan(sequence, 0, -1, 320, &result, &error) && result.displaySize == QSize(320, 180), "coprime preview rejected");
    sequence.width = 8192; sequence.height = 16;
    require(makeSequencePreviewPlan(sequence, 0, -1, 320, &result, &error) && result.displaySize == QSize(320, 1), "thin preview rejected");
    sequence.width = 1920; sequence.height = 1080; sequence.frameRate = {30000, 1001};
    for (auto& track : sequence.videoTracks) for (auto& clip : track.clips) clip.sourceRate = sequence.frameRate;
    require(makeSequencePreviewPlan(sequence, 7, 17, 320, &result, &error), error);
    require(result.firstSample == 11211 && result.endSample == 27227, "fractional boundaries drifted");

    const auto checkUnavailableAsset = [&](const QVariantMap& sourceBaseline, const QString& sourceName, const QString& mediaType,
                                           const QString& expectedClipId, const QString& expectedTrackId,
                                           const QString& expectedStatus, qint64 expectedFrame) {
        QVariantMap asset;
        for (const auto& value : f.projects.mediaAssets()) {
            const auto item = value.toMap();
            if (item.value("sourceName").toString() == sourceName) { asset = item; break; }
        }
        require(!asset.isEmpty(), "preview fixture asset not found: " + sourceName);
        const auto path = QDir(f.projects.currentProjectPath()).filePath(asset.value("relativePath").toString());
        const auto original = bytes(path);
        if (expectedStatus == "missing") require(QFile::remove(path), "could not remove project-owned fixture asset");
        else {
            require(original.size() > 1, "fixture asset is too small for the size-change check");
            QFile changed(path); require(changed.open(QIODevice::WriteOnly | QIODevice::Truncate)
                && changed.write(original.left(original.size() - 1)) == original.size() - 1, "change project-owned fixture asset size");
            changed.close();
        }
        const auto planWithMissingMedia = f.preview.plan(sourceBaseline, 0, -1, 320);
        if (QFile::exists(path)) require(QFile::remove(path), "remove project-owned fixture mutation before restore");
        QFile restore(path);
        require(restore.open(QIODevice::WriteOnly | QIODevice::NewOnly) && restore.write(original) == original.size(), "restore project-owned fixture asset");
        restore.close();
        require(planWithMissingMedia.value("ready").toBool(), "missing physical media should remain inspectable: " + planWithMissingMedia.value("error").toString());
        const auto missing = planWithMissingMedia.value("missingMediaIssues").toList();
        const auto issue = std::find_if(missing.cbegin(), missing.cend(), [&](const auto& value) {
            const auto item = value.toMap();
            return item.value("clipId").toString() == expectedClipId;
        });
        require(issue != missing.cend(), "missing media issue omitted its referencing clip");
        const auto item = issue->toMap();
        require(item.value("trackId").toString() == expectedTrackId && item.value("mediaType").toString() == mediaType
            && item.value("status").toString() == expectedStatus && item.value("sequenceFrame").toLongLong() == expectedFrame,
            "missing media issue lost exact track, type, status or sequence frame");
    };
    const auto baseline = f.baseline();
    const auto sequenceValue = baseline.value("sequence").toMap();
    const auto videoTrack = sequenceValue.value("videoTracks").toList().first().toMap();
    const auto videoClip = videoTrack.value("clips").toList().first().toMap();
    checkUnavailableAsset(baseline, "red.mp4", "video", videoClip.value("id").toString(), videoTrack.value("id").toString(), "missing", 0);
    checkUnavailableAsset(baseline, "red.mp4", "video", videoClip.value("id").toString(), videoTrack.value("id").toString(), "size_changed", 0);
    const auto audioTrack = sequenceValue.value("audioTracks").toList().first().toMap();
    const auto audioClip = audioTrack.value("clips").toList().first().toMap();
    const auto movedAudioClip = audioClip.value("id").toString();
    require(f.projects.changeEditSequenceClip(baseline, movedAudioClip, {{"start", qint64(9600)}}), f.projects.errorMessage());
    const auto shiftedBaseline = f.baseline();
    checkUnavailableAsset(shiftedBaseline, "silence.wav", "audio", movedAudioClip, audioTrack.value("id").toString(), "missing", 5);
    require(f.projects.changeEditSequenceClip(f.baseline(), movedAudioClip, {{"start", qint64(0)}}), f.projects.errorMessage());
}
void frameAnalysis()
{
    const auto bytesFor = [](QRgb color) {
        QImage image(4, 2, QImage::Format_RGBA64); image.fill(color);
        return QByteArray(reinterpret_cast<const char*>(image.constBits()), qsizetype(image.sizeInBytes()));
    };
    const QList<QByteArray> frames{bytesFor(qRgb(0,0,0)),bytesFor(qRgb(0,0,0)),
        bytesFor(qRgb(255,0,0)),bytesFor(qRgb(255,0,0)),bytesFor(qRgb(0,0,255))};
    std::atomic_bool cancelled{false};
    const auto result = analyzeSequencePreviewFrames(10,15,QSize(4,2),[&](qint64 frame,QByteArray* output,QString*) {
        if (frame < 10 || frame >= 15) return false;
        *output = frames[qsizetype(frame-10)]; return true;
    },cancelled);
    require(result.success && result.report["state"] == "complete" && result.report["analyzedFrames"] == 5,
        "Bounded preview-frame analysis did not complete");
    bool blackRun=false, duplicateRun=false;
    for (const auto& item : result.report["findings"].toList()) {
        const auto finding=item.toMap();
        if (finding["rule"] == "near_black") blackRun = finding["firstFrame"] == 10 && finding["endFrame"] == 12;
        if (finding["rule"] == "repeated_preview_frame") duplicateRun = finding["firstFrame"] == 12 && finding["endFrame"] == 14;
    }
    require(blackRun && duplicateRun,"Black/duplicate frame runs or frame locations were incorrect");

    project::EditSequenceDraft sequence; sequence.width = 1920; sequence.height = 1080;
    project::SequenceVideoTrack videoTrack; videoTrack.id = "video-track"; videoTrack.name = "画面";
    project::SequenceVideoClip videoClip; videoClip.id = "video-clip"; videoClip.source.assetId = "asset";
    videoClip.source.streamIndex = 0; videoClip.startFrame = 10; videoClip.timelineFrames = 20;
    videoTrack.clips.append(videoClip); sequence.videoTracks.append(videoTrack);
    SequenceDecodedSource source; source.assetId = "asset"; source.probe.mediaType = "video";
    source.probe.streamIndex = 0; source.probe.width = 720; source.probe.height = 576;
    source.probe.attributes = QJsonObject{{"video", QJsonObject{{"aspectNumerator", 16}, {"aspectDenominator", 15}}}};
    SequenceSubtitleOverlay subtitleA; subtitleA.bindingId = "subtitle-a";
    subtitleA.style.x = .1; subtitleA.style.y = .8; subtitleA.style.width = .8; subtitleA.style.height = .12;
    subtitleA.cues.append({"segment-a", "第一句", 0, 48000, 0});
    SequenceSubtitleOverlay subtitleB = subtitleA; subtitleB.bindingId = "subtitle-b";
    subtitleB.cues[0].segmentId = "segment-b"; subtitleB.cues[0].text = "第二句";
    project::SequenceGraphicTrack graphicTrack; graphicTrack.id = "graphic-track"; graphicTrack.name = "标题";
    project::SequenceGraphicClip graphic; graphic.id = "graphic-clip"; graphic.name = "下三分之一标题";
    graphic.kind = "text"; graphic.start = {0, 1}; graphic.end = {2, 1};
    graphic.x = .2; graphic.y = .82; graphic.width = .3; graphic.height = .06;
    graphicTrack.clips.append(graphic); sequence.graphicTracks.append(graphicTrack);
    const auto context = analyzeSequencePreviewContext(sequence, {source}, {subtitleA, subtitleB}, 10, 30);
    bool aspectRisk = false, subtitleRisk = false, graphicRisk = false;
    for (const auto& item : context["findings"].toList()) {
        const auto finding = item.toMap();
        if (finding["rule"] == "aspect_ratio_risk")
            aspectRisk = finding["firstFrame"] == 10 && finding["endFrame"] == 30 && finding["requiresHumanReview"].toBool();
        if (finding["rule"] == "subtitle_overlap_risk")
            subtitleRisk = finding["firstFrame"] == 10 && finding["endFrame"] == 25;
        if (finding["rule"] == "subtitle_graphic_overlap_risk")
            graphicRisk = finding["firstFrame"] == 10 && finding["graphicClip"] == "graphic-clip";
    }
    require(aspectRisk && subtitleRisk && graphicRisk,
        "Timeline context risks did not identify mismatched display aspect and overlapping subtitle/title boxes at exact frames");

    auto gapSequence = sequence;
    gapSequence.videoTracks[0].clips[0].timelineFrames = 5;
    auto laterClip = gapSequence.videoTracks[0].clips[0];
    laterClip.id = "later-video-clip"; laterClip.startFrame = 18; laterClip.timelineFrames = 12;
    gapSequence.videoTracks[0].clips.append(laterClip);
    const auto gapContext = analyzeSequencePreviewContext(gapSequence, {source}, {}, 10, 30);
    bool exactPictureGap = false;
    for (const auto& item : gapContext["findings"].toList()) {
        const auto finding = item.toMap();
        if (finding["rule"] == "picture_gap")
            exactPictureGap = finding["firstFrame"] == 15 && finding["endFrame"] == 18
                && finding["sequenceFrame"] == 15 && finding["requiresHumanReview"].toBool()
                && finding["message"].toString().contains("时间线空隙");
    }
    require(exactPictureGap, "An uncovered timeline interval was not reported separately from near-black source frames");
    auto coveringTrack = gapSequence.videoTracks[0];
    coveringTrack.id = "covering-track"; coveringTrack.name = "覆盖画面";
    coveringTrack.clips[0].id = "covering-clip"; coveringTrack.clips[0].startFrame = 15;
    coveringTrack.clips[0].timelineFrames = 3;
    gapSequence.videoTracks.append(coveringTrack);
    const auto coveredGapContext = analyzeSequencePreviewContext(gapSequence, {source}, {}, 10, 30);
    const auto coveredGapFindings = coveredGapContext["findings"].toList();
    require(std::none_of(coveredGapFindings.cbegin(), coveredGapFindings.cend(),
        [](const auto& item) { return item.toMap()["rule"] == "picture_gap"; }),
        "A clip on another visible video track did not cover the apparent picture gap");
    gapSequence.videoTracks[1].visible = false;
    const auto hiddenCoverageContext = analyzeSequencePreviewContext(gapSequence, {source}, {}, 10, 30);
    const auto hiddenCoverageFindings = hiddenCoverageContext["findings"].toList();
    require(std::any_of(hiddenCoverageFindings.cbegin(), hiddenCoverageFindings.cend(), [](const auto& item) {
        const auto finding = item.toMap();
        return finding["rule"] == "picture_gap" && finding["firstFrame"] == 15 && finding["endFrame"] == 18;
    }), "A hidden track incorrectly counted as visible picture coverage");

    auto syncSequence = sequence;
    SequenceAudioTrack syncAudioTrack; syncAudioTrack.id = "sync-audio-track"; syncAudioTrack.name = "现场声音";
    SequenceAudioClip syncAudioClip; syncAudioClip.id = "sync-audio-clip"; syncAudioClip.source.assetId = "sync-audio-asset";
    syncAudioClip.sourceSampleCount = syncAudioClip.sourceOut = 48000; syncAudioClip.startSample = 19200;
    syncAudioTrack.clips.append(syncAudioClip); syncSequence.audioTracks.append(syncAudioTrack);
    const auto videoSync = captureSequenceSyncPoint(syncSequence, "video-clip");
    const auto audioSync = captureSequenceSyncPoint(syncSequence, "sync-audio-clip");
    require(videoSync && audioSync, "Could not capture source and timeline points for confirmed AV synchronization");
    SequenceSyncGroup syncGroup; syncGroup.id = "sync-group"; syncGroup.name = "现场录制视听同步";
    syncGroup.referenceId = "video-clip"; syncGroup.members = {*videoSync, *audioSync};
    syncSequence.syncGroups.append(syncGroup);
    const auto alignedContext = analyzeSequencePreviewContext(syncSequence, {}, {}, 10, 30);
    const auto alignedFindings = alignedContext["findings"].toList();
    require(std::none_of(alignedFindings.cbegin(), alignedFindings.cend(),
        [](const auto& item) { return item.toMap()["rule"] == "sync_reference_drift"; }),
        "A confirmed AV synchronization group produced a drift finding without edits");
    syncSequence.audioTracks[0].clips[0].startSample += 1920;
    const auto driftContext = analyzeSequencePreviewContext(syncSequence, {}, {}, 10, 30);
    bool syncDrift = false;
    for (const auto& item : driftContext["findings"].toList()) {
        const auto finding = item.toMap();
        if (finding["rule"] == "sync_reference_drift")
            syncDrift = finding["mediaType"] == "audio" && finding["trackId"] == "sync-audio-track"
                && finding["clipId"] == "sync-audio-clip" && finding["firstFrame"] == 11
                && finding["endFrame"] == 12 && finding["driftNumerator"] == 1
                && finding["driftDenominator"] == 25 && finding["requiresHumanReview"].toBool();
    }
    require(syncDrift && driftContext["method"].toString().contains("不检测口型或声学同步"),
        "A moved audio clip was not reported at its exact frame with its rational drift and analysis limits");

    sequence.width = 1440; sequence.height = 1080; // Same 4:3 display aspect as this source's 16:15 pixel aspect.
    const auto matching = analyzeSequencePreviewContext(sequence, {source}, {}, 10, 30);
    const auto matchingFindings = matching["findings"].toList();
    require(std::none_of(matchingFindings.cbegin(), matchingFindings.cend(),
        [](const auto& item) { return item.toMap()["rule"] == "aspect_ratio_risk"; }),
        "Matching source and sequence display aspects produced a false risk");

    QImage texture(48, 27, QImage::Format_RGBA64);
    for (int y = 0; y < texture.height(); ++y) for (int x = 0; x < texture.width(); ++x) {
        const int level = 24 + (x * 73 + y * 151 + x * y * 17) % 220;
        texture.setPixelColor(x, y, QColor(level, level, level));
    }
    QList<QByteArray> jitterFrames;
    for (int frame = 0; frame < 10; ++frame) {
        QImage shifted(texture.size(), texture.format()); const int offset = frame % 2;
        for (int y = 0; y < texture.height(); ++y) for (int x = 0; x < texture.width(); ++x)
            shifted.setPixelColor(x, y, texture.pixelColor(std::clamp(x - offset, 0, texture.width() - 1), y));
        jitterFrames.append(QByteArray(reinterpret_cast<const char*>(shifted.constBits()), qsizetype(shifted.sizeInBytes())));
    }
    std::atomic_bool jitterCancelled{false};
    const auto jitter = analyzeSequencePreviewFrames(20, 30, texture.size(), [&](qint64 frame, QByteArray* output, QString*) {
        *output = jitterFrames[qsizetype(frame - 20)]; return true;
    }, jitterCancelled);
    bool jitterLocated = false;
    for (const auto& item : jitter.report["findings"].toList()) {
        const auto finding = item.toMap();
        if (finding["rule"] == "camera_jitter_risk")
            jitterLocated = finding["firstFrame"] == 20 && finding["endFrame"] == 30 && finding["requiresHumanReview"].toBool();
    }
    require(jitter.success && jitterLocated && jitter.report["method"].toString().contains("48×27"),
        "Alternating global preview shifts were not reported with a bounded human-review method");
    const auto stable = analyzeSequencePreviewFrames(0, 10, texture.size(), [&](qint64, QByteArray* output, QString*) {
        *output = jitterFrames[0]; return true;
    }, jitterCancelled);
    const auto stableFindings = stable.report["findings"].toList();
    require(std::none_of(stableFindings.cbegin(), stableFindings.cend(),
        [](const auto& item) { return item.toMap()["rule"] == "camera_jitter_risk"; }),
        "A stable textured picture produced a camera-jitter risk");

    QImage softTexture(texture.size(), texture.format());
    for (int y = 0; y < texture.height(); ++y) for (int x = 0; x < texture.width(); ++x) {
        const int level = std::clamp(int(std::lround(128.0 + 78.0 * std::sin(x / 7.0) + 42.0 * std::cos(y / 6.0))), 0, 255);
        softTexture.setPixelColor(x, y, QColor(level, level, level));
    }
    QList<QByteArray> blurFrames;
    for (int frame = 0; frame < 10; ++frame) {
        QImage shifted(softTexture.size(), softTexture.format()); const int offset = frame % 2;
        for (int y = 0; y < softTexture.height(); ++y) for (int x = 0; x < softTexture.width(); ++x)
            shifted.setPixelColor(x, y, softTexture.pixelColor(std::clamp(x - offset, 0, softTexture.width() - 1), y));
        blurFrames.append(QByteArray(reinterpret_cast<const char*>(shifted.constBits()), qsizetype(shifted.sizeInBytes())));
    }
    const auto motionBlur = analyzeSequencePreviewFrames(40, 50, softTexture.size(), [&](qint64 frame, QByteArray* output, QString*) {
        *output = blurFrames[qsizetype(frame - 40)]; return true;
    }, jitterCancelled);
    bool blurLocated = false;
    for (const auto& item : motionBlur.report["findings"].toList()) {
        const auto finding = item.toMap();
        if (finding["rule"] == "motion_blur_risk")
            blurLocated = finding["firstFrame"] == 40 && finding["endFrame"] == 50
                && finding["requiresHumanReview"].toBool();
    }
    require(motionBlur.success && blurLocated && motionBlur.report["method"].toString().contains("拉普拉斯方差"),
        "Moving soft frames did not produce a bounded motion-blur risk prompt");
    const auto sharpMotion = analyzeSequencePreviewFrames(50, 60, texture.size(), [&](qint64 frame, QByteArray* output, QString*) {
        *output = jitterFrames[qsizetype(frame - 50)]; return true;
    }, jitterCancelled);
    const auto sharpFindings = sharpMotion.report["findings"].toList();
    require(std::none_of(sharpFindings.cbegin(), sharpFindings.cend(),
        [](const auto& item) { return item.toMap()["rule"] == "motion_blur_risk"; }),
        "Sharp moving texture produced a motion-blur risk");

    const auto skipped=analyzeSequencePreviewFrames(0,1000,QSize(1280,720),
        [](qint64,QByteArray*,QString*) { return false; },cancelled);
    require(skipped.success && skipped.report["state"] == "skipped" && skipped.report["analyzedFrames"] == 0,
        "Large preview analysis exceeded its explicit pixel budget");
    cancelled.store(true);
    const auto stopped=analyzeSequencePreviewFrames(0,5,QSize(4,2),
        [&](qint64,QByteArray* output,QString*) { *output=frames[0]; return true; },cancelled);
    require(!stopped.success && stopped.report.isEmpty(),"Cancelled image scan published a partial report");
    std::cout << "PASS bounded pixel scan, alternating global-motion jitter risk, and timeline-context aspect/subtitle checks\n";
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
        && f.preview.report()["peak"].toDouble() == 0,
        "actual device playback report wrong");
    const auto signalReport = f.preview.report()["audioSignalAnalysis"].toMap();
    bool hasSilentChannel = false;
    const auto savedSequence = saved["sequence"].toMap();
    const auto audioClip = savedSequence["audioTracks"].toList()[0].toMap()["clips"].toList()[0].toMap();
    for (const auto& entry : signalReport["findings"].toList()) if (entry.toMap()["rule"] == "silent") {
        hasSilentChannel = true;
        require(entry.toMap()["id"].toString().size() == 64,
            "Mixed-signal finding did not get a stable version-scoped identity");
        const auto targets = entry.toMap()["editTargets"].toList();
        require(std::any_of(targets.cbegin(), targets.cend(), [&](const auto& target) { return target.toMap()["clipId"] == audioClip["id"]; }),
            "Mixed-signal finding did not identify its source track clip");
        require(entry.toMap()["sequenceFrame"].toLongLong() >= f.preview.report()["firstFrame"].toLongLong()
            && entry.toMap()["sequenceFrame"].toLongLong() < f.preview.report()["endFrame"].toLongLong(),
            "Mixed-signal finding did not map to the selected timeline range");
    }
    require(signalReport["sampleRate"] == 48000 && hasSilentChannel,
        "Verified sequence mix did not expose channel-localized signal findings");
    const auto videoReport=f.preview.report()["videoFrameAnalysis"].toMap();
    bool blackGap=false, explicitPictureGap=false;
    const auto videoTracks = savedSequence["videoTracks"].toList();
    const auto firstVideoClip = videoTracks[0].toMap()["clips"].toList()[0].toMap();
    const auto secondVideoClip = videoTracks[0].toMap()["clips"].toList()[1].toMap();
    for(const auto& entry:videoReport["findings"].toList()) if(entry.toMap()["rule"]=="near_black") {
        const auto finding=entry.toMap();
        if (finding["firstFrame"].toLongLong()<=30&&finding["endFrame"].toLongLong()>25) {
            require(finding["id"].toString().size() == 64,
                "Video finding did not get a stable version-scoped identity");
            const auto targets=finding["editTargets"].toList();
            const auto hasTarget=[&](const QVariantMap& clip) { return std::any_of(targets.cbegin(),targets.cend(),[&](const auto& target) { return target.toMap()["clipId"]==clip["id"]; }); };
            blackGap=hasTarget(firstVideoClip)&&hasTarget(secondVideoClip);
        }
    }
    for (const auto& entry : videoReport["findings"].toList()) if (entry.toMap()["rule"] == "picture_gap") {
        const auto finding = entry.toMap();
        if (finding["firstFrame"].toLongLong() == 25 && finding["endFrame"].toLongLong() == 30) {
            const auto targets = finding["editTargets"].toList();
            const auto hasTarget = [&](const QVariantMap& clip) {
                return std::any_of(targets.cbegin(), targets.cend(), [&](const auto& target) { return target.toMap()["clipId"] == clip["id"]; });
            };
            explicitPictureGap = finding["sequenceFrame"].toLongLong() == 25
                && hasTarget(firstVideoClip) && hasTarget(secondVideoClip);
        }
    }
    require(videoReport["state"]=="complete"&&videoReport["analyzedFrames"]==70&&blackGap&&explicitPictureGap,
        "Actual prepared sequence did not report and locate its explicit black picture gap");
    require(f.baseline() == saved && bytes(f.red) == red && bytes(f.blue) == blue && bytes(f.wave) == wave, "preview changed saved state/originals");
    std::cout << "Device playback: " << f.preview.report()["publishedVideoFrames"].toLongLong() << " published, "
        << f.preview.report()["skippedVideoFrames"].toLongLong() << " frames skipped by device-position callbacks.\n";
}
void actualSyncDriftWorkspace(Fixture& f)
{
    const auto originalVersion = f.version;
    const auto originalBaseline = f.projects.editSequenceSnapshot(originalVersion);
    const auto syncVersion = f.projects.copyEditSequence(originalBaseline, "Sync drift review copy");
    require(!syncVersion.isEmpty(), "could not create isolated AV sync review copy: " + f.projects.errorMessage());
    f.version = syncVersion;
    auto baseline = f.baseline();
    const auto sequence = baseline["sequence"].toMap();
    const auto videoClipId = sequence["videoTracks"].toList()[0].toMap()["clips"].toList()[0].toMap()["id"].toString();
    const auto audioTrack = sequence["audioTracks"].toList()[0].toMap();
    const auto audioClipId = audioTrack["clips"].toList()[0].toMap()["id"].toString();
    const QVariantMap createSync{{"groupId", QString{}}, {"memberIds", QStringList{videoClipId, audioClipId}},
        {"name", QStringLiteral("实拍视听同步")}, {"operation", QStringLiteral("create")}, {"referenceId", videoClipId}};
    auto syncPreview = f.projects.previewEditSequenceSynchronization(baseline, createSync);
    require(syncPreview["ready"].toBool() && f.projects.applyEditSequenceSynchronization(baseline, createSync,
        syncPreview["confirmation"].toString()), "could not confirm test AV sync group: " + f.projects.errorMessage());
    baseline = f.baseline();
    const auto syncGroups = baseline["sequence"].toMap()["syncGroups"].toList();
    require(syncGroups.size() == 1, "confirmed AV sync group was not saved");
    const QVariantMap unlinkSync{{"groupId", syncGroups[0].toMap()["id"].toString()}, {"memberIds", QStringList{}},
        {"name", QString{}}, {"operation", QStringLiteral("unlink")}, {"referenceId", QString{}}};
    syncPreview = f.projects.previewEditSequenceSynchronization(baseline, unlinkSync);
    require(syncPreview["ready"].toBool() && f.projects.applyEditSequenceSynchronization(baseline, unlinkSync,
        syncPreview["confirmation"].toString()), "could not unlink test AV sync group: " + f.projects.errorMessage());
    baseline = f.baseline();
    const QStringList movedIds{audioClipId};
    const auto movePreview = f.projects.previewEditSequenceMove(baseline, movedIds, "1");
    require(movePreview["ready"].toBool() && f.projects.applyEditSequenceMove(baseline, movedIds, "1",
        movePreview["confirmation"].toString()), "could not move test audio from confirmed sync: " + f.projects.errorMessage());
    require(f.preview.start(f.baseline(), 0, 5, 320), f.preview.message());
    waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && f.preview.report()["playbackCompleted"].toBool(), f.preview.message());
    bool playbackFinding = false;
    for (const auto& entry : f.preview.report()["audioSignalAnalysis"].toMap()["findings"].toList()) {
        const auto finding = entry.toMap();
        if (finding["rule"] != "sync_reference_drift") continue;
        const auto targets = finding["editTargets"].toList();
        playbackFinding = finding["category"] == "audio" && finding["sequenceFrame"] == 1
            && finding["driftNumerator"] == 1 && finding["driftDenominator"] == 25
            && targets.size() == 1 && targets[0].toMap()["clipId"] == audioClipId
            && targets[0].toMap()["trackId"] == audioTrack["id"];
    }
    require(playbackFinding, "completed playback did not route the exact confirmed-sync drift to its audio clip editor");
    bool workspaceFinding = false;
    for (const auto& entry : f.preview.report()["versionFindings"].toMap()["findings"].toList())
        if (entry.toMap()["rule"] == "sync_reference_drift" && entry.toMap()["category"] == "audio") workspaceFinding = true;
    require(workspaceFinding, "version review workspace did not retain the confirmed-sync drift finding");
    f.version = originalVersion;
    std::cout << "PASS actual confirmed AV sync drift appears in audio findings and version workspace with exact editor target\n";
}
void changedFormatPlayback(Fixture& f)
{
    const auto original = f.baseline()["sequence"].toMap();
    const QVariantMap format{{"width", 1080}, {"height", 1920}, {"channels", 1}, {"rateNumerator", 50}, {"rateDenominator", 1}};
    require(f.projects.changeEditSequenceFormat(f.baseline(), format, true), f.projects.errorMessage());
    bool sawRed = false, sawBlue = false;
    const auto connection = QObject::connect(&f.preview, &SequencePreviewController::frameChanged, [&] {
        if (f.preview.status() != "playing" || !f.preview.frameAvailable()) return;
        const auto frame = f.preview.frames()->state();
        require(frame.image.size() == QSize(180, 320), "changed portrait extent was not rendered");
        const auto color = frame.image.pixelColor(90, 160); const auto seconds = frame.positionTicks / 10000000.0;
        if (seconds > .2 && seconds < .8) { require(color.red() > 200 && color.blue() < 20, "changed-rate first shot wrong"); sawRed = true; }
        if (seconds > 1.25 && seconds < 2.0) { require(color.blue() > 200 && color.red() < 20, "changed-rate second shot wrong"); sawBlue = true; }
        require(frame.image.pixelColor(90, 5).lightness() < 2, "portrait fitting stretched landscape picture");
    });
    require(f.preview.start(f.baseline(), 0, -1, 320), f.preview.message());
    waitFor([&] { return !f.preview.busy(); }); QObject::disconnect(connection);
    require(f.preview.status() == "completed" && sawRed && sawBlue && f.preview.report()["channels"] == 1
        && f.preview.report()["playedSamples"] == 134400 && f.preview.report()["endFrame"] == 140,
        "mono/portrait/rate change did not reach actual device playback: " + f.preview.message());
    require(f.projects.undoEditSequence(f.baseline()), f.projects.errorMessage());
    const auto restored = f.baseline()["sequence"].toMap();
    require(restored["width"] == original["width"] && restored["height"] == original["height"]
        && restored["frameRate"] == original["frameRate"] && restored["channels"] == original["channels"], "format playback prevented undo");
    std::cout << "PASS actual mono device playback, changed 50fps/portrait fitting, unchanged real duration and undo\n";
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
void navigation(Fixture& f)
{
    const auto before = f.baseline();
    require(!f.preview.seekFrame(0) && !f.preview.stepFrame(1), "idle seek accepted");
    require(f.preview.start(before, 5, 65, 320), f.preview.message());
    waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); });
    require(f.preview.status() == "playing", f.preview.message()); f.preview.pause(true);
    require(f.preview.seekFrame(35), f.preview.message());
    waitFor([&] { return f.preview.positionFrame() == 35 || !f.preview.busy(); });
    require(f.preview.busy() && f.preview.status() == "paused", f.preview.message());
    auto color = f.preview.frames()->state().image.pixelColor(160, 90);
    require(color.blue() > 200 && color.red() < 20 && f.preview.positionSeconds() == 1.4, "seek did not publish actual blue frame/sample origin");
    require(f.preview.seekFrame(10) && f.preview.stepFrame(1) && f.preview.stepFrame(1) && f.preview.stepFrame(-1), "rapid steps rejected");
    waitFor([&] { return f.preview.positionFrame() == 11 || !f.preview.busy(); });
    color = f.preview.frames()->state().image.pixelColor(160, 90);
    require(color.red() > 200 && color.blue() < 20, "reverse seek did not show actual red frame");
    const auto pausedFrame = f.preview.positionFrame(); events(120);
    require(f.preview.positionFrame() == pausedFrame && f.preview.status() == "paused", "stepped frame advanced while paused");
    require(!f.preview.seekFrame(4) && !f.preview.seekFrame(65) && !f.preview.seekFrame(10.5), "seek exceeded half-open prepared range");
    require(f.preview.seekFrame(27), f.preview.message()); waitFor([&] { return f.preview.positionFrame() == 27 || !f.preview.busy(); });
    color = f.preview.frames()->state().image.pixelColor(160, 90); require(color.red() < 5 && color.blue() < 5, "gap seek did not show black");
    require(f.preview.seekFrame(60), f.preview.message()); waitFor([&] { return f.preview.positionFrame() == 60 || !f.preview.busy(); });
    f.preview.pause(false); waitFor([&] { return !f.preview.busy(); });
    require(f.preview.status() == "completed" && !f.preview.report()["playbackCompleted"].toBool()
        && f.preview.report()["seekCount"].toInt() >= 4 && f.baseline() == before, "seeking falsely claimed full continuous playback or changed edit");
    f.preview.setLoop(true); bool wrapped = false; qint64 lastFrame = -1;
    const auto connection = QObject::connect(&f.preview, &SequencePreviewController::frameChanged, [&] {
        const auto current = f.preview.positionFrame();
        if (current >= 0 && lastFrame >= 0 && current < lastFrame) { wrapped = true; f.preview.setLoop(false); }
        if (current >= 0) lastFrame = current;
    });
    require(f.preview.start(before, 5, 20, 320), f.preview.message()); waitFor([&] { return !f.preview.busy(); });
    QObject::disconnect(connection);
    require(wrapped && f.preview.status() == "completed" && f.preview.report()["completedPasses"].toInt() >= 2
        && f.preview.report()["playbackCompleted"].toBool(), "loop did not repeat prepared range or finish after disabling");
    f.preview.setLoop(true); require(f.preview.start(before, 5, 20, 320), f.preview.message());
    waitFor([&] { return f.preview.status() == "playing" || !f.preview.busy(); });
    f.preview.pause(true); require(f.preview.seekFrame(10), f.preview.message()); f.preview.cancel();
    waitFor([&] { return !f.preview.busy(); }); f.preview.setLoop(false);
    require(f.preview.status() == "cancelled" && !f.preview.frameAvailable() && !f.projects.audioIoBusy(), "seek/loop cancel leaked device or old frame");
    std::cout << "Actual frame seek/step, last-request-wins, pause, loop, coverage reporting and cancellation passed.\n";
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
    require(f.preview.status() == "failed", "modified original accepted after playback: " + f.preview.status() + " " + f.preview.message());
    require(f.preview.report().empty() && !f.preview.frameAvailable(), "changed original retained an obsolete report or picture");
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
        Fixture fixture(workers, QString::fromLocal8Bit(argv[4])); plans(fixture); frameAnalysis();
        actualPlayback(fixture); actualSyncDriftWorkspace(fixture); proxyPlayback(fixture, workers);
        changedFormatPlayback(fixture); persistentPictures(fixture, workers);
        actualSubtitles(fixture); navigation(fixture); controls(fixture, workers);
        std::cout << "Real sequence preview, scaled picture, device clock, pause/cancel/retry passed.\n"; return 0;
    } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
