#include "../src/project/sequencemotionbinding.h"
#include "../src/project/sequencemotiongeometry.h"
#include "../src/project/sequencemotiontrackcodec.h"
#include "../src/project/editsequencecodec.h"
#include "../src/media/sequenceeffectrender.h"
#include "../src/media/motionframe.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QUuid>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::project;
using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line())+": "+text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
SequenceMotionTrack track(bool camera)
{
    SequenceMotionTrack result; result.firstFrame = 10; result.endFrame = 31; result.analysisSize = {320,180}; result.inputDigest = QString(64,'a');
    result.settings = camera ? FrameMotionSettings{FrameMotionKind::camera,{}} : FrameMotionSettings{FrameMotionKind::region,{.1,.25,.2,.25}};
    result.result.complete = true; result.result.algorithm = sequenceMotionAlgorithm(result.settings.kind);
    for (int index = 0; index < 21; ++index) {
        FrameMotionObservation item; item.sourceFrame = 10+index; item.located = true;
        if (camera) {
            item.evidencePoints = 100; item.confidence = 1;
            if (index) item.transform[2] = (index%2 ? .025 : -.025)+index*.003;
        } else {
            item.region = result.settings.region.translated(index*.01,index*.005);
            item.transform = {1,0,index*.01,0,1,index*.005};
        }
        result.result.observations.append(item);
    }
    return result;
}
EditSequenceDraft sequence(bool camera)
{
    EditSequenceDraft result; result.sequenceId = id(); result.versionId = id(); result.revisionId = id(); result.episodeId = id();
    result.name = "Motion"; result.language = "中文"; result.width = 320; result.height = 180;
    SequenceVideoClip clip; clip.id = id(); clip.source = {id(),QString(64,'a'),id(),0}; clip.sourceFrameCount = 100; clip.sourceIn = 10; clip.sourceOut = 31;
    auto effect = defaultSequenceVideoEffect(camera ? "stabilize" : "trackedMask",100,id()); effect.firstFrame = 10; effect.endFrame = 31;
    effect.enabled = true; effect.motion = track(camera); clip.effects = {effect}; result.videoTracks = {{id(),"Video",true,{clip}}};
    auto& saved = result.videoTracks[0].clips[0].effects[0]; saved.motion->inputDigest = sequenceMotionInputDigest(result,clip.id,saved.id,clip.effects);
    return result;
}
void codecAndIdentity()
{
    QString error;
    for (bool camera : {false,true}) {
        auto original = sequence(camera); require(validateEditSequence(original,&error) && validateSequenceMotionBindings(original,&error),error);
        QByteArray bytes; EditSequenceDraft restored;
        require(encodeEditSequence(original,&bytes,&error) && decodeEditSequence(bytes,&restored,&error) && restored == original,error);
        auto json = QJsonDocument::fromJson(bytes).object(); require(json["formatVersion"] == 24,"motion must use format24");
        for (int version : {17,21,22,23,25}) { auto bad = json; bad["formatVersion"] = version;
            require(!decodeEditSequence(QJsonDocument(bad).toJson(),&restored,&error) && restored == original,"old/future format accepted motion"); }
        auto& effect = original.videoTracks[0].clips[0].effects[0]; const auto evidence = *effect.motion;
        effect.parameters["offsetX"].keys = {{10,0,"linear"},{20,.05,"linear"},{30,0,"hold"}};
        require(validateEditSequence(original,&error) && validateSequenceMotionBindings(original,&error) && *effect.motion == evidence,"correction changed analysis evidence");
        original.name = "Renamed"; original.versionId = id(); original.videoTracks[0].clips[0].startFrame = 40;
        require(validateSequenceMotionBindings(original,&error),"name/version/timeline move invalidated native track");
        const auto valid = original;
        original.width = 640; require(!validateSequenceMotionBindings(original,&error),"changed canvas accepted old track"); original = valid;
        original.videoTracks[0].clips[0].source.sha256 = QString(64,'b'); require(!validateSequenceMotionBindings(original,&error),"changed original accepted"); original = valid;
        original.videoTracks[0].clips[0].effects.prepend(defaultSequenceVideoEffect("crop",100,id()));
        require(!validateSequenceMotionBindings(original,&error),"changed preceding stack accepted"); original = valid;
        original.videoTracks[0].clips[0].effects[0].firstFrame = 9; require(!validateSequenceMotionBindings(original,&error),"unanalyzed frame accepted");
        original.videoTracks[0].clips[0].effects[0].enabled = false; require(validateSequenceMotionBindings(original,&error),"disabled stale motion blocked processing");
        require(encodeEditSequence(original,&bytes,&error) && QJsonDocument::fromJson(bytes).object()["formatVersion"] == 24,"disabled motion lost version");
        auto malformed = sequenceMotionTrackJson(evidence); malformed["algorithm"] = "unknown"; bool rejected = false;
        try { readSequenceMotionTrack(malformed); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected,"unknown algorithm accepted by persistence");
    }
    std::cout << "PASS format24 and disabled motion, strict codec, correction evidence, source/canvas/preceding identity and unchanged native moves\n";
}
void stabilize()
{
    auto motion = track(true); QString error; StabilizationSettings settings; MotionMatrix matrix;
    settings.radius = 2; require(sequenceStabilizationMatrix(motion,20,settings,&matrix,&error),error);
    double weighted = 0; const int weights[]{1,2,3,2,1};
    for (int i = 8; i <= 12; ++i) weighted += ((i%2 ? .025 : -.025)+i*.003)*weights[i-8];
    require(std::abs(matrix[2]-(weighted/9-.005)) < 1e-12 && std::abs(matrix[5]) < 1e-12,"triangular smoothing lost pan or jitter formula");
    settings.radius = 0; require(sequenceStabilizationMatrix(motion,20,settings,&matrix,&error),error);
    require(std::abs(matrix[2]) < 1e-12,"zero smoothing radius changed path");
    settings.mode = "lock";
    for (int index = 1; index < 21; ++index) {
        const double angle = index*.2, scale = 1+index*.01, a = std::cos(angle)*scale, c = std::sin(angle)*scale;
        motion.result.observations[index].transform = {a,-c*180/320,index*.002,c*320/180,a,index*.001};
        require(sequenceStabilizationMatrix(motion,10+index,settings,&matrix,&error),error);
        // 独立造出的旋转／缩放／位移作用于三点后，应由锁定稳定恢复到原坐标。
        for (const QPointF p : {QPointF(.2,.3),QPointF(.7,.2),QPointF(.8,.8)}) {
            const double x = a*p.x()-c*180/320*p.y()+index*.002, y = c*320/180*p.x()+a*p.y()+index*.001;
            require(std::hypot(matrix[0]*x+matrix[1]*y+matrix[2]-p.x(),matrix[3]*x+matrix[4]*y+matrix[5]-p.y()) < 1e-12,"lock failed independent transform truth");
        }
    }
    settings.mode = "smooth"; settings.radius = 2;
    require(sequenceStabilizationMatrix(motion,26,settings,&matrix,&error),error);
    // 线性旋转跨越 π 时仍应连续，不能出现接近 180° 的反向跳变。
    require(std::abs(std::atan2(matrix[3]*180/320,matrix[0])) < .01,"angle wrap discontinuity");
    QImage input(320,180,QImage::Format_RGBA64); input.fill(Qt::black);
    for (int y = 26; y < 66; ++y) for (int x = 48; x < 88; ++x) reinterpret_cast<QRgba64*>(input.scanLine(y))[x] = QRgba64::fromRgba64(65535,0,0,65535);
    QImage output; require(warpMotionFrame(input,{1,0,-8./320,0,1,4./180},&output,&error),error);
    require(output.pixelColor(40,30) == QColor(Qt::red) && output.pixelColor(79,69) == QColor(Qt::red)
        && output.pixelColor(80,69) == QColor(Qt::black) && output.pixelColor(319,100).alpha() == 0,"integer stabilization pixels/border incorrect");
    const auto unchanged = output; std::atomic_bool cancelled{true};
    require(!warpMotionFrame(input,{1,0,0,0,1,0},&output,&error,&cancelled) && output == unchanged,"cancel overwrote picture");
    require(!warpMotionFrame(input,{0,0,0,0,0,0},&output,&error) && output == unchanged,"singular warp accepted");
    std::cout << "PASS independent smooth/lock geometry, rotation unwrap, exact stabilized pixels, transparent border, cancellation and singular rejection\n";
}
void trackedMask()
{
    auto s = sequence(false); auto& effect = s.videoTracks[0].clips[0].effects[0];
    effect.mask->contours[0].points = {{.1,.25},{.3,.25},{.3,.5},{.1,.5}};
    QImage input(320,180,QImage::Format_RGBA64); input.fill(Qt::red); QString error; SequenceEffectLayer layer;
    require(renderSequenceVideoEffects(input,input.size(),input.rect(),20,{effect},&layer,&error),error);
    require(layer.image.pixelColor(80,65).alpha() == 255 && layer.image.pixelColor(40,65).alpha() == 0,"mask did not follow translated object");
    effect.parameters["offsetX"].keys = {{10,0,"linear"},{20,.1,"linear"},{30,0,"hold"}};
    const auto evidence = effect.motion; require(renderSequenceVideoEffects(input,input.size(),input.rect(),20,{effect},&layer,&error),error);
    require(layer.image.pixelColor(80,65).alpha() == 0 && layer.image.pixelColor(120,65).alpha() == 255 && effect.motion == evidence,"local mask correction lost evidence or pixels");
    effect.enabled = false; require(renderSequenceVideoEffects(input,input.size(),input.rect(),20,{effect},&layer,&error) && layer.image == input,"disabled tracked mask changed source");
    auto lost = track(false); auto& last = lost.result.observations.last(); last.located = false; last.region = {}; last.transform = {1,0,0,0,1,0}; last.reason = "Object lost"; lost.result.complete = false;
    require(validateSequenceMotionTrack(lost,100,&error),error);
    QList<QPolygonF> result{QPolygonF{{0,0},{1,0},{1,1}}}; const auto before = result;
    require(!sequenceTrackedContours(lost,30,before,{0,0},{1,1},&result,&error) && result == before,"lost track froze/overwrote output");
    auto invalid = lost; invalid.firstFrame = std::numeric_limits<qint64>::max(); invalid.endFrame = std::numeric_limits<qint64>::min();
    require(!validateSequenceMotionTrack(invalid,100,&error),"overflow range accepted");
    std::cout << "PASS moving mask, independent local correction, immutable evidence, disable, loss refusal and range overflow guard\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc,argv);
    try { codecAndIdentity(); stabilize(); trackedMask(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
