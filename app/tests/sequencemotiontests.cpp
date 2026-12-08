#include "../src/media/sequencemotionjob.h"
#include "../src/media/sequencemotioncontroller.h"
#include "../src/media/sequencemediasession.h"
#include "../src/media/sequencepicturesnapshot.h"
#include "../src/media/decodedmediaprobeclient.h"
#include "../src/media/mediaworkerclient.h"
#include "../src/project/projectcontroller.h"
#include "../src/project/sequencemotioninputplan.h"
#include "../src/project/sequencevideoeffectcodec.h"
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QSettings>
#include <QTemporaryDir>
#include <QThread>
#include <QUuid>
#include <QtEndian>
#include <cmath>
#include <algorithm>
#include <cstdint>
#include <functional>
#include <iostream>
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
    while (!done() && timer.elapsed() < 30000) { QCoreApplication::processEvents(QEventLoop::AllEvents,10); QThread::msleep(2); }
    require(done(),"motion controller timed out");
}
QByteArray read(const QString& path)
{ QFile file(path); require(file.open(QIODevice::ReadOnly), file.errorString()); return file.readAll(); }
void write(const QString& path, const QByteArray& data)
{ QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), file.errorString()); }
int texture(int x, int y, int salt)
{
    std::uint32_t value = std::uint32_t(x / 3 + 719 * (y / 3) + salt);
    value = (value ^ (value >> 16)) * 0x45d9f3bU; value = (value ^ (value >> 16)) * 0x45d9f3bU;
    return int((value ^ (value >> 16)) % 180) + 45;
}
struct Inputs { ProjectInfo project; ProjectDraft draft; };
struct Fixture {
    QTemporaryDir root;
    ProjectController projects;
    QString version, clipId, path;
    QList<SequenceVideoEffect> effects;
    FrameMotionSettings settings;
    Fixture(const SequenceMotionWorkers& workers, const QString& encoder, bool camera = true, const QString& color = "sdr")
    {
        require(root.isValid(), "temporary directory");
        const auto raw = root.filePath("frames.rgb"), video = root.filePath("frames.mp4");
        QByteArray data; data.reserve(24 * 320 * 180 * 3);
        for (int frame = 0; frame < 24; ++frame) for (int y = 0; y < 180; ++y) for (int x = 0; x < 320; ++x) {
            int value = 0;
            if (frame < 22) {
                if (camera) value = texture(x - frame + 100, y - frame / 3 + 100, 73);
                else {
                    const int localX = x - (32 + frame * 3), localY = y - (45 + frame / 2);
                    value = localX >= 0 && localX < 64 && localY >= 0 && localY < 48
                        ? texture(localX, localY, 983) : texture(x, y, 127) / 6;
                }
            }
            data.append(char(value)); data.append(char(value)); data.append(char(value));
        }
        write(raw, data);
        QString filter = "setsar=1,setfield=prog";
        if (color != "unknown") filter += color == "hdr"
            ? ",setparams=range=limited:color_primaries=bt2020:color_trc=smpte2084:colorspace=bt2020nc"
            : ",setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709";
        QStringList arguments{"-nostdin", "-v", "error", "-f", "rawvideo", "-pixel_format", "rgb24", "-video_size", "320x180",
            "-framerate", "24000/1001", "-i", raw, "-vf", filter, "-pix_fmt", "yuv420p", "-c:v", "libopenh264", "-b:v", "4000000",
            "-chroma_sample_location", "left"};
        if (color != "unknown") arguments += QStringList{"-colorspace", color == "hdr" ? "bt2020nc" : "bt709",
            "-color_primaries", color == "hdr" ? "bt2020" : "bt709", "-color_trc", color == "hdr" ? "smpte2084" : "bt709", "-color_range", "tv"};
        arguments.append(video); QProcess process; process.start(encoder, arguments);
        const bool encoded = process.waitForFinished(30000) && process.exitCode() == 0;
        require(encoded, QString::fromUtf8(process.readAllStandardError()));
        const bool created = projects.setLibraryRoot(root.filePath("library")) && projects.createProject("Motion", {}, "series")
            && projects.createScene() && projects.createShot(projects.scenes()[0].toMap()["id"].toString());
        require(created, projects.errorMessage());
        const auto shot = projects.shots()[0].toMap()["id"].toString();
        const bool imported = projects.importShotMediaAsset(shot, "video", QUrl::fromLocalFile(video), "picture");
        require(imported, projects.errorMessage());
        version = projects.createEditSequence(projects.editSequenceSnapshot(), "Motion", "中文", 50, 1, 320, 180);
        require(!version.isEmpty(), projects.errorMessage());
        const auto asset = projects.mediaAssets()[0].toMap(); path = QDir(projects.currentProjectPath()).filePath(asset["relativePath"].toString());
        DecodedStreamProbe probe; QString error; std::atomic_bool cancelled{false};
        require(probeMediaInWorker(workers.probe, {path, asset["sha256"].toString(), asset["fileSize"].toLongLong(), 0}, cancelled, &probe, &error), error);
        require(probe.frameRate == FrameRate{24000,1001} && probe.frameCount == 24, "fixture frame rate/count");
        clipId = id(); SequenceVideoClip clip{clipId, shot, {asset["id"].toString(), probe.sha256, probe.revisionId, 0}, probe.frameRate, probe.frameCount, 3, 21, 10};
        const bool appended = projects.appendEditSequenceClip(baseline(), baseline()["sequence"].toMap()["videoTracks"].toList()[0].toMap()["id"].toString(), clip);
        require(appended, projects.errorMessage());
        const QVariantMap retime{{"clipId",clipId},{"sourceIn",3},{"sourceOut",21},{"numerator",2},{"denominator",1},{"reverse",true},{"freezeFrame",-1},{"freezeDuration",0}};
        const auto review = projects.previewEditSequenceVideoRetime(baseline(), retime);
        const bool retimed = review["ready"].toBool() && projects.applyEditSequenceVideoRetime(baseline(), retime, review["confirmation"].toString());
        require(retimed, projects.errorMessage());
        auto crop = defaultSequenceVideoEffect("crop",24,id()); crop.parameters["left"].value = .03;
        auto selected = defaultSequenceVideoEffect("mask",24,id()); selected.mask->inverted = true;
        auto after = defaultSequenceVideoEffect("composite",24,id()); after.parameters["opacity"].value = 0;
        effects = {crop,selected,after};
        settings = camera ? FrameMotionSettings{FrameMotionKind::camera,{}} : FrameMotionSettings{FrameMotionKind::region,{38. / 320,46. / 180,64. / 320,48. / 180}};
    }
    QVariantMap baseline() { return projects.editSequenceSnapshot(version); }
    Inputs input(qint64 first = 2, qint64 end = 20) {
        Inputs result; QString error; require(projects.captureEditSequence(baseline(),&result.project,&result.draft,&error),error);
        bool found = false;
        for (auto& sequence : result.draft.editSequences) if (sequence.versionId == version) {
            EditSequenceDraft planned;
            require(makeSequenceMotionInput(sequence,clipId,effects[1].id,effects,first,end,&planned,&error),error);
            const auto& clip = planned.videoTracks[0].clips[0];
            require(planned.frameRate == FrameRate{24000,1001} && clip.sourceIn == first && clip.sourceOut == end && clip.startFrame == 0
                && !clip.retime && !clip.timing && clip.effects.size() == 1 && clip.effects[0].id == effects[0].id, "native range/preceding effects");
            sequence = std::move(planned); found = true;
        }
        require(found,"sequence missing"); return result;
    }
    SequenceMotionOutcome analyze(const SequenceMotionWorkers& workers, qint64 first = 2, qint64 end = 20, const QString& consent = {}) {
        const auto inputs = input(first,end); std::atomic_bool cancelled{false};
        return analyzeSequenceMotionInput(inputs.project,inputs.draft,version,settings,320,workers,cancelled,consent);
    }
};
SequenceMotionResult actual(Fixture& fixture, const SequenceMotionWorkers& workers)
{
    const auto before = fixture.baseline(), history = fixture.projects.editSequenceHistory(before); const auto bytes = read(fixture.path);
    const auto outcome = fixture.analyze(workers);
    require(outcome.success && outcome.analysis.complete && outcome.analysis.observations.size() == 18, outcome.error);
    require(outcome.requestSha256.size() == 32 && outcome.analysis.algorithm == sequenceMotionAlgorithm(fixture.settings.kind), "missing analysis identity");
    double worst = 0;
    for (const auto& item : outcome.analysis.observations) {
        require(item.located && item.sourceFrame >= 2 && item.sourceFrame < 20, "invalid located frame");
        if (fixture.settings.kind == FrameMotionKind::camera) {
            for (const QPointF point : {QPointF(.2,.2),QPointF(.8,.2),QPointF(.2,.8),QPointF(.8,.8)}) {
                const auto& m = item.transform;
                const double dx = (m[0] * point.x() + m[1] * point.y() + m[2] - point.x()) * 320;
                const double dy = (m[3] * point.x() + m[4] * point.y() + m[5] - point.y()) * 180;
                const double distance = std::hypot(dx - (item.sourceFrame - 2),dy - item.sourceFrame / 3);
                worst = std::max(worst,distance); require(distance < 2, QStringLiteral("encoded camera truth error %1 px").arg(distance));
            }
        } else {
            const QRectF expected((32. + item.sourceFrame * 3) / 320,(45. + item.sourceFrame / 2) / 180,64. / 320,48. / 180);
            const auto intersection = expected.intersected(item.region); const double area = intersection.width() * intersection.height();
            const double iou = area / (expected.width() * expected.height() + item.region.width() * item.region.height() - area);
            require(iou > .7, QStringLiteral("encoded target overlap %1 at frame %2").arg(iou).arg(item.sourceFrame));
        }
    }
    const auto repeat = fixture.analyze(workers);
    require(repeat.success && repeat.analysis.observations.size() == 18 && repeat.compatibility["digest"] == outcome.compatibility["digest"], "retry changed confirmation identity");
    const auto lost = fixture.analyze(workers,2,24);
    require(lost.success && !lost.analysis.complete && !lost.analysis.observations.last().located
        && lost.analysis.observations.last().sourceFrame == 22 && !lost.analysis.observations.last().reason.isEmpty(), lost.error + " / missing explicit loss at black frame");
    require(fixture.baseline() == before && fixture.projects.editSequenceHistory(before) == history && read(fixture.path) == bytes, "analysis changed saved project/history/original");
    std::cout << "PASS real encoded " << (fixture.settings.kind == FrameMotionKind::camera ? "camera" : "region")
        << ", fractional source frames, reverse/speed isolation, preceding effects, loss, repeat, unchanged source; camera error=" << worst << " px\n";
    return outcome.analysis;
}
void contract(Fixture& fixture, const SequenceMotionWorkers& workers, const SequenceMotionResult& analysis)
{
    const auto input = fixture.input(); SequenceMediaSession session; std::atomic_bool cancelled{false}; QString error;
    require(session.prepare(input.project,input.draft,fixture.version,workers.probe,cancelled,&error),error);
    SequenceMotionRequest request; request.settings = fixture.settings; request.displaySize = {320,180};
    require(makeSequenceRenderSnapshot(session,&request.snapshot,&error),error);
    QByteArray bytes; require(encodeSequenceMotionRequest(request,&bytes,&error),error);
    const auto hash = QCryptographicHash::hash(bytes,QCryptographicHash::Sha256);
    SequenceMotionRequest decoded; require(decodeSequenceMotionRequest(bytes,&decoded,&error),error);
    const auto requestJson = QJsonDocument::fromJson(bytes).object();
    for (const auto& key : {QString("algorithm"),QString("kind"),QString("width")}) {
        auto invalid = requestJson; invalid[key] = "invalid"; const auto oldWidth = decoded.displaySize;
        require(!decodeSequenceMotionRequest(QJsonDocument(invalid).toJson(),&decoded,&error) && decoded.displaySize == oldWidth, "bad request accepted/overwrote output");
    }
    require(encodeSequenceMotionResult(analysis,request,hash,&bytes,&error),error);
    SequenceMotionResult restored; require(decodeSequenceMotionResult(bytes,request,hash,&restored,&error),error);
    const auto json = QJsonDocument::fromJson(bytes).object();
    const auto reject = [&](QJsonObject invalid) {
        const auto old = restored.observations.size();
        require(!decodeSequenceMotionResult(QJsonDocument(invalid).toJson(),request,hash,&restored,&error)
            && restored.observations.size() == old && restored.complete, "bad result accepted/overwrote output");
    };
    auto invalid = json; invalid["algorithm"] = "unreviewed-v2"; reject(invalid);
    invalid = json; invalid["requestSha256"] = QString(64,'0'); reject(invalid);
    invalid = json; invalid["unexpected"] = true; reject(invalid);
    invalid = json; invalid["complete"] = false; reject(invalid);
    auto observations = json["observations"].toArray(); observations.removeLast(); invalid = json; invalid["observations"] = observations; reject(invalid);
    observations = json["observations"].toArray(); auto item = observations[1].toObject(); item["frame"] = 2; observations[1] = item;
    invalid = json; invalid["observations"] = observations; reject(invalid);
    observations = json["observations"].toArray(); item = observations[0].toObject(); item["transform"] = QJsonArray{1,0,.01,0,1,0}; observations[0] = item;
    invalid = json; invalid["observations"] = observations; reject(invalid);
    observations = json["observations"].toArray(); item = observations[1].toObject(); item["transform"] = QJsonArray{1,.2,0,0,1,0}; observations[1] = item;
    invalid = json; invalid["observations"] = observations; reject(invalid);
    require(!decodeSequenceMotionResult(bytes.left(bytes.size() / 2),request,hash,&restored,&error) && restored.complete, "truncated result accepted");
    std::cout << "PASS request/result protocol, algorithm/hash identity, count/frame order, seed transform, truncation and output preservation\n";
}
void failures(Fixture& fixture, SequenceMotionWorkers workers)
{
    const auto input = fixture.input(); std::atomic_bool cancelled{true};
    auto result = analyzeSequenceMotionInput(input.project,input.draft,fixture.version,fixture.settings,320,workers,cancelled);
    require(!result.success && result.analysis.observations.isEmpty(),"cancelled analysis returned result");
    cancelled = false;
    result = analyzeSequenceMotionInput(input.project,input.draft,fixture.version,fixture.settings,321,workers,cancelled);
    require(!result.success && result.analysis.observations.isEmpty(),"unsupported analysis size accepted");
    const auto good = workers; workers.motion = fixture.root.filePath("missing-worker.exe"); result = fixture.analyze(workers);
    require(!result.success && !result.confirmationNeeded && result.analysis.observations.isEmpty(), "missing worker success");
    workers = good; workers.timeoutMilliseconds = 1; result = fixture.analyze(workers);
    require(!result.success && result.analysis.observations.isEmpty(),"timeout returned result");
    // 独立缺件目录，不修改实际组件包，也不依赖系统 PATH 补齐运行库。
    QTemporaryDir broken; require(broken.isValid(),"missing runtime directory");
    const auto copy = broken.filePath("SceneForgeMotionWorker.exe"); require(QFile::copy(good.motion,copy),"worker copy");
    QJsonObject receipt{{"sentinel",true}}; QString error;
    const auto environment = isolatedMediaWorkerEnvironment(copy);
    require(!runMediaWorker(copy,broken.filePath("request.json"),{},1000,cancelled,&receipt,&error,&environment)
        && error.contains(QStringLiteral("缺少运行库")) && receipt["sentinel"].toBool(),"incomplete runtime was started or receipt overwritten");
    const auto original = read(fixture.path); auto modified = original; modified[modified.size() - 1] ^= char(1); write(fixture.path,modified);
    result = fixture.analyze(good); write(fixture.path,original);
    require(!result.success && result.analysis.observations.isEmpty(),"changed original accepted");
    const auto baseline = fixture.baseline(); ProjectInfo info; ProjectDraft draft;
    require(fixture.projects.captureEditSequence(baseline,&info,&draft,&error),error);
    for (const auto& sequence : draft.editSequences) if (sequence.versionId == fixture.version) {
        EditSequenceDraft output; output.name = "keep";
        for (const auto& range : {std::pair<qint64,qint64>{-1,4},{1,2},{0,25},{0,10001}})
            require(!makeSequenceMotionInput(sequence,fixture.clipId,fixture.effects[1].id,fixture.effects,range.first,range.second,&output,&error)
                && output.name == "keep", "bad range accepted/overwrote output");
    }
    std::cout << "PASS cancellation, size/range rejection, missing worker/runtime, timeout and changed original\n";
}
void compatibility(const SequenceMotionWorkers& workers, const QString& encoder)
{
    Fixture hdr(workers,encoder,true,"hdr"); auto outcome = hdr.analyze(workers);
    require(!outcome.success && outcome.confirmationNeeded && outcome.analysis.observations.isEmpty(),"HDR used without confirmation");
    const auto digest = outcome.compatibility["digest"].toString(); require(!digest.isEmpty(),"HDR digest missing");
    outcome = hdr.analyze(workers,2,19,digest); require(outcome.confirmationNeeded && !outcome.success,"old range confirmation reused");
    outcome = hdr.analyze(workers,2,20,digest); require(outcome.success && outcome.analysis.complete,outcome.error);
    Fixture unknown(workers,encoder,true,"unknown"); outcome = unknown.analyze(workers);
    require(!outcome.success && !outcome.confirmationNeeded && !outcome.compatibility["allowed"].toBool()
        && outcome.analysis.observations.isEmpty(),"unknown color accepted");
    std::cout << "PASS real HDR confirmation/re-probe, range identity and unknown-color refusal\n";
}
void controller(Fixture& fixture, const SequenceMotionWorkers& workers)
{
    SequenceMotionController controller(&fixture.projects,nullptr,workers);
    auto effect = defaultSequenceVideoEffect(fixture.settings.kind == FrameMotionKind::camera ? "stabilize" : "trackedMask",24,id());
    QList<SequenceVideoEffect> effects{fixture.effects[0],effect};
    QVariantMap options{{"firstFrame",2},{"endFrame",20},{"maximumDimension",320},{"x",fixture.settings.region.x()},
        {"y",fixture.settings.region.y()},{"width",fixture.settings.region.width()},{"height",fixture.settings.region.height()}};
    const auto select = [&] { return controller.select(fixture.baseline(),fixture.clipId,effect.id,sequenceVideoEffectsJson(effects).toVariantList(),options); };
    const auto before = fixture.baseline(), history = fixture.projects.editSequenceHistory(before);
    require(select() && controller.start() && fixture.projects.audioIoBusy() && !controller.start(),controller.message());
    controller.cancel(); waitFor([&] { return !controller.busy(); });
    require(controller.status() == "cancelled" && controller.summary().isEmpty() && !fixture.projects.audioIoBusy(),"cancel leaked candidate or lock");
    require(select() && controller.start(),controller.message()); options["firstFrame"] = 3;
    require(select(),controller.message()); const auto changedKey = controller.requestKey(); waitFor([&] { return !controller.busy(); });
    require(controller.requestKey() == changedKey && controller.status() == "selected" && controller.summary().isEmpty(),"late old selection published result");
    options["firstFrame"] = 2; require(select() && controller.start(),controller.message()); waitFor([&] { return !controller.busy(); });
    require(controller.status() == "ready" && controller.summary()["complete"].toBool() && controller.summary()["locatedFrames"].toInt() == 18,controller.message());
    const auto key = controller.requestKey();
    require(controller.observation(key,2)["located"].toBool() && controller.observation("old",2).isEmpty() && controller.observation(key,2.5).isEmpty(),"observation identity or frame guard");
    effects[1].parameters["offsetX"].value = .02;
    require(select() && controller.requestKey() == key && controller.status() == "ready","manual correction discarded compatible analysis");
    const auto adopted = controller.adopt(key,sequenceVideoEffectsJson(effects).toVariantList(),false);
    require(adopted["ready"].toBool() && fixture.baseline() == before && fixture.projects.editSequenceHistory(before) == history,"adopt wrote formal project");
    const auto candidate = adopted["effects"].toList()[1].toMap();
    require(candidate["enabled"].toBool() && candidate["firstFrame"] == 2 && candidate["endFrame"] == 20
        && candidate["parameters"].toMap()["offsetX"].toMap()["value"].toDouble() == .02,"adopt lost correction/range");
    const auto inspected = controller.inspectStored(before,fixture.clipId,effect.id,adopted["effects"].toList(),19);
    require(inspected["valid"].toBool() && inspected["summary"].toMap()["path"].toList().size() == 18
        && inspected["observation"].toMap()["located"].toBool(),"adopted track inspection missing geometry");
    if (effect.kind == "trackedMask") {
        const auto points = candidate["mask"].toMap()["contours"].toList()[0].toMap()["points"].toList();
        require(!points.isEmpty() && candidate["mask"] != sequenceVideoEffectsJson({effect}).first().toObject()["mask"].toVariant(),"new tracked mask remained full canvas");
    }
    effects[0].parameters["left"].value = .1;
    require(!controller.adopt(key,sequenceVideoEffectsJson(effects).toVariantList(),false)["ready"].toBool(),"stale preceding effect adopted");
    auto invalidInspection = adopted["effects"].toList(); invalidInspection[0] = sequenceVideoEffectsJson({effects[0]}).first().toVariant();
    require(!controller.inspectStored(before,fixture.clipId,effect.id,invalidInspection,19)["valid"].toBool(),"stale stored track reported valid");
    effects[0] = fixture.effects[0];
    if (effect.kind == "trackedMask") {
        auto oldSeed = readSequenceVideoEffects(QJsonValue::fromVariant(adopted["effects"]));
        oldSeed[1].mask->keys = {{5,"linear",oldSeed[1].mask->contours}};
        const auto oldValues = sequenceVideoEffectsJson(oldSeed).toVariantList(); options["firstFrame"] = 3;
        require(controller.select(before,fixture.clipId,effect.id,oldValues,options) && controller.start(),controller.message());
        waitFor([&] { return !controller.busy(); }); require(controller.status() == "ready",controller.message());
        require(!controller.adopt(controller.requestKey(),oldValues,false)["ready"].toBool(),"changed seed silently reused old mask coordinates");
        const auto reset = controller.adopt(controller.requestKey(),oldValues,false,true);
        require(reset["ready"].toBool() && reset["effects"].toList()[1].toMap()["mask"].toMap()["keys"].toList().isEmpty()
            && reset["effects"].toList()[1].toMap()["parameters"].toMap()["offsetX"].toMap()["value"].toDouble() == .02,"explicit seed reset lost correction or retained old shape keys");
        require(fixture.baseline() == before,"seed reset wrote formal project"); options["firstFrame"] = 2;
    }
    options["endFrame"] = 24; require(select() && controller.start(),controller.message()); waitFor([&] { return !controller.busy(); });
    require(controller.status() == "partial" && controller.summary()["locatedEndFrame"] == 22 && !controller.observation(controller.requestKey(),22)["located"].toBool(),"loss not explicit in controller");
    require(!controller.adopt(controller.requestKey(),sequenceVideoEffectsJson(effects).toVariantList(),false)["ready"].toBool(),"partial adopted without explicit choice");
    const auto partial = controller.adopt(controller.requestKey(),sequenceVideoEffectsJson(effects).toVariantList(),true);
    require(partial["ready"].toBool() && partial["partial"].toBool() && partial["effects"].toList()[1].toMap()["endFrame"] == 22,"partial was not restricted to located frames");
    const QVariantMap values{{"clipId",fixture.clipId},{"effects",partial["effects"]}};
    const auto review = fixture.projects.previewEditSequenceVideoEffects(before,values); require(review["ready"].toBool(),review["error"].toString());
    bool motionSummary = false;
    for (const auto& row : review["changes"].toList()) if (row.toMap()["field"].toString().contains(QStringLiteral("运动轨迹"))) motionSummary = true;
    require(motionSummary && review["changes"].toList().size() < 150,"motion review exposed raw frame records instead of a bounded summary");
    const bool saved = fixture.projects.applyEditSequenceVideoEffects(before,values,review["confirmation"].toString()); require(saved,fixture.projects.errorMessage());
    require(controller.status() == "stale" && controller.summary().isEmpty() && !controller.selected(),"saved revision retained old candidate");
    require(!controller.select(before,fixture.clipId,effect.id,sequenceVideoEffectsJson(effects).toVariantList(),options),"old baseline selected");
    require(controller.select(fixture.baseline(),fixture.clipId,effect.id,partial["effects"].toList(),options),
        "partial effect could not reanalyze beyond its shortened range");
    require(select() && controller.start(),controller.message()); controller.clear(); waitFor([&] { return !controller.busy(); });
    require(controller.status() == "idle" && controller.summary().isEmpty() && !fixture.projects.audioIoBusy(),"closed controller received old result");
    std::cout << "PASS async motion cancel/retry, selection/revision/close guards, observation identity, correction preservation, explicit partial adoption and formal confirmation\n";
}
// 对实际编码视频执行分析、采用、确认后的像素链路；以图像差异与已知移动主体校验最终效果。
void renderedEffects(Fixture& fixture, const SequenceMotionWorkers& workers)
{
    const auto bytes = read(fixture.path); auto baseline = fixture.baseline();
    auto pending = readSequenceVideoEffects(QJsonValue::fromVariant(baseline["sequence"].toMap()["videoTracks"].toList()[0].toMap()["clips"].toList()[0].toMap()["effects"]));
    pending[1].parameters["offsetX"].value = 0;
    if (pending[1].kind == "stabilize") pending[1].mode = "lock";
    const QVariantMap values{{"clipId",fixture.clipId},{"effects",sequenceVideoEffectsJson(pending).toVariantList()}};
    const auto review = fixture.projects.previewEditSequenceVideoEffects(baseline,values);
    require(review["ready"].toBool() && review["motionWarning"].toString().isEmpty(),review["error"].toString());
    require(fixture.projects.applyEditSequenceVideoEffects(baseline,values,review["confirmation"].toString()),"save final motion settings");
    ProjectInfo info; ProjectDraft saved; QString error; require(fixture.projects.captureEditSequence(fixture.baseline(),&info,&saved,&error),error);
    const auto pictureWorker = QDir(QCoreApplication::applicationDirPath()).filePath("sequence-video/SceneForgePictureWorker.exe");
    std::atomic_bool cancelled{false};
    const auto render = [&](const QList<SequenceVideoEffect>& effects, bool expectFailure = false) {
        auto draft = saved;
        for (auto& sequence : draft.editSequences) if (sequence.versionId == fixture.version) {
            auto& clip = sequence.videoTracks[0].clips[0]; sequence.frameRate = clip.sourceRate;
            clip.sourceIn = 2; clip.sourceOut = 20; clip.startFrame = 0; clip.timelineFrames = 0; clip.retime.reset(); clip.timing.reset(); clip.window.reset(); clip.effects = effects;
        }
        auto session = std::make_shared<SequenceMediaSession>();
        require(session->prepare(info,draft,fixture.version,workers.probe,cancelled,&error),error);
        SequencePictureSnapshot pictures;
        const bool ready = pictures.prepare(pictureWorker,session,0,18,cancelled,&error,30000,maximumSequencePictureBytes,{320,180});
        if (expectFailure) { require(!ready && error.contains(QStringLiteral("运动分析")),"stale motion did not block real renderer: " + error); return QList<SequenceVideoFrame>{}; }
        require(ready,error); QList<SequenceVideoFrame> frames;
        for (const qint64 position : {0LL,17LL}) { SequenceVideoFrame frame; require(pictures.readFrame(position,cancelled,&frame,&error),error); frames.append(frame); }
        return frames;
    };
    auto disabled = pending; disabled[1].enabled = false;
    const auto raw = render(disabled), processed = render(pending);
    const auto pixel = [](const SequenceVideoFrame& frame, int x, int y) {
        return double(qFromLittleEndian<quint16>(frame.rgba64.constData()+(y*frame.width+x)*8))/257.;
    };
    if (pending[1].kind == "stabilize") {
        const auto difference = [&](const SequenceVideoFrame& a, const SequenceVideoFrame& b) {
            double total = 0; for (int y=25;y<150;++y) for (int x=40;x<270;++x) total += std::abs(pixel(a,x,y)-pixel(b,x,y));
            return total/(125*230);
        };
        const double rawError = difference(raw[0],raw[1]), stableError = difference(processed[0],processed[1]);
        require(rawError > 20 && stableError < rawError*.65,QStringLiteral("real stability residual %1 vs original %2").arg(stableError).arg(rawError));
        auto corrected = pending; corrected[1].parameters["offsetX"].value = .05; const auto shifted = render(corrected);
        double errorSum = 0; for (int y=30;y<140;++y) for (int x=60;x<250;++x) errorSum += std::abs(pixel(shifted[1],x,y)-pixel(processed[1],x-16,y));
        require(errorSum/(110*190) < 1,"manual stabilization correction lost pixel displacement");
        std::cout << "PASS real saved stabilization residual=" << stableError << " vs original=" << rawError << ", manual 16px correction\n";
    } else {
        for (int index=0;index<2;++index) {
            const int native = index ? 19 : 2; int left=320,top=180,right=-1,bottom=-1;
            for (int y=0;y<180;++y) for (int x=0;x<320;++x) if (pixel(processed[index],x,y)>2) {
                left=std::min(left,x); top=std::min(top,y); right=std::max(right,x); bottom=std::max(bottom,y);
            }
            const QRectF actual(left,top,right-left+1,bottom-top+1), expected(32+native*3,45+native/2,64,48);
            const auto overlap = actual.intersected(expected); const double area = overlap.width()*overlap.height();
            require(area/(actual.width()*actual.height()+64*48-area) > .7,"rendered tracked mask missed moving object");
            require(pixel(processed[index],10,100) == 0 && pixel(raw[index],10,100)>2,"tracking did not expose lower black background");
        }
        auto corrected = pending; corrected[1].parameters["offsetX"].value = .2; const auto moved = render(corrected);
        require(pixel(moved[1],100,70) == 0 && pixel(processed[1],100,70)>2,"tracked mask manual offset did not change retained region");
        std::cout << "PASS real saved tracked mask follows known object at first/last native frames, background and manual correction\n";
    }
    const auto precedingOnly = render({pending[0]});
    require(raw[0].rgba64 == precedingOnly[0].rgba64 && raw[1].rgba64 == precedingOnly[1].rgba64,"disabled motion changed real decoded output");
    auto changed = pending; changed[0].parameters["left"].value = .1; render(changed,true);
    changed[1].enabled = false; render(changed);
    require(read(fixture.path) == bytes,"motion effect changed original video");
}
}
int main(int argc, char** argv)
{
    QCoreApplication application(argc,argv); QTemporaryDir settings;
    QCoreApplication::setOrganizationName("SceneForgeTests"); QCoreApplication::setApplicationName("SequenceMotionTests");
    QSettings::setDefaultFormat(QSettings::IniFormat);
    QSettings::setPath(QSettings::IniFormat,QSettings::UserScope,settings.filePath("user"));
    QSettings::setPath(QSettings::IniFormat,QSettings::SystemScope,settings.filePath("system"));
    try {
        require(argc == 4,"expected probe/motion/encoder");
        const SequenceMotionWorkers workers{QString::fromLocal8Bit(argv[1]),QString::fromLocal8Bit(argv[2])};
        const auto encoder = QString::fromLocal8Bit(argv[3]);
        Fixture camera(workers,encoder); const auto result = actual(camera,workers); contract(camera,workers,result); failures(camera,workers);
        Fixture region(workers,encoder,false); actual(region,workers); compatibility(workers,encoder);
        controller(camera,workers); controller(region,workers);
        renderedEffects(camera,workers); renderedEffects(region,workers); return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
