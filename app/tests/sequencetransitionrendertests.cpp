#include "../src/media/sequencemltvideograph.h"
#include "../src/media/sequencepicturesnapshot.h"
#include "../src/project/shotmediaasset.h"
#include <Mlt.h>
#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QProcess>
#include <QPoint>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::media;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& error, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + error).toUtf8().toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QByteArray read(const QString& path) { QFile f(path); require(f.open(QIODevice::ReadOnly), f.errorString()); return f.readAll(); }
void write(const QString& path, const QByteArray& bytes)
{ QFile f(path); require(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(), f.errorString()); }
int pixel(const SequenceVideoFrame& frame, int x, int y, int channel)
{ return qFromLittleEndian<quint16>(frame.rgba64.constData() + (qsizetype(y) * frame.width + x) * 8 + channel * 2); }
// 独立于产品色彩转换与转场实现，按原始 YUV 样本计算普通显示屏的 sRGB 编码。
double reference(int input, int frame, int x)
{
    const auto encoded = (32 + input * 40 + frame * 2 + (x < 80 ? 0 : 12) - 16) / 219.;
    const auto linear = std::pow(encoded, 2.4);
    return (linear <= .0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1 / 2.4) - .055) * 65535;
}
struct Fixture {
    QTemporaryDir root; ProjectInfo info; ProjectDraft draft;
    QList<DecodedStreamProbe> probes; QList<QByteArray> originals; QString probe, picture, error;
    std::atomic_bool cancelled{false};
    Fixture(const QStringList& args) : probe(args[1]), picture(args[3]) {
        info.id = id(); info.path = root.path(); EpisodeDraft episode; episode.id = id(); draft.episodes = {episode};
        for (int input = 0; input < 3; ++input) {
            QByteArray raw;
            for (int frame = 0; frame < 32; ++frame) {
                QByteArray pixels(160 * 90 * 3 / 2, char(128));
                for (int y = 0; y < 90; ++y) for (int x = 0; x < 160; ++x)
                    pixels[y * 160 + x] = char(32 + input * 40 + frame * 2 + (x < 80 ? 0 : 12));
                raw += pixels;
            }
            const auto rawPath = root.filePath(QString("source%1.yuv").arg(input)), path = root.filePath(QString("source%1.mkv").arg(input));
            write(rawPath, raw); QProcess encoder;
            encoder.start(args[2], {"-nostdin", "-v", "error", "-n", "-f", "rawvideo", "-pixel_format", "yuv420p",
                "-video_size", "160x90", "-framerate", "25", "-i", rawPath,
                "-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=bt709:color_trc=bt709:colorspace=bt709",
                "-c:v", "ffv1", "-level", "3", "-threads", "2", "-color_range", "tv", "-colorspace", "bt709",
                "-color_primaries", "bt709", "-color_trc", "bt709", "-chroma_sample_location", "left", path});
            require(encoder.waitForFinished(30000) && encoder.exitCode() == 0 && encoder.exitStatus() == QProcess::NormalExit,
                QString::fromUtf8(encoder.readAllStandardError()));
            MediaAssetDraft asset; DecodedStreamProbe result;
            require(storeShotMediaAsset(info.path, path, "video", &asset, &error)
                && probeMediaInWorker(probe, {path, asset.sha256, asset.fileSize, 0}, cancelled, &result, &error), error);
            require(result.frameRate == FrameRate{25, 1} && result.frameCount == 32, "actual fixture timing");
            draft.mediaAssets.append(asset); probes.append(result); originals.append(read(path));
        }
        EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = episode.id;
        s.name = "真实转场"; s.language = "中文"; s.frameRate = {25, 1}; s.width = 160; s.height = 90;
        s.videoTracks = {{id(), "镜头", true, {clip(0, 0, 8, 20), clip(1, 12, 10, 22)}}};
        s.videoTransitions = {{id(), "叠化", "dissolve", true, s.videoTracks[0].clips[0].id, s.videoTracks[0].clips[1].id,
            frameBoundary(3, s.frameRate), frameBoundary(4, s.frameRate)}};
        draft.editSequences = {s};
    }
    SequenceVideoClip clip(int input, qint64 start, qint64 first, qint64 last) {
        const auto& asset = draft.mediaAssets[input]; const auto& source = probes[input]; SequenceVideoClip c;
        c.id = id(); c.source = {asset.id, asset.sha256, source.revisionId, 0}; c.sourceRate = source.frameRate;
        c.sourceFrameCount = source.frameCount; c.startFrame = start; c.sourceIn = first; c.sourceOut = last; return c;
    }
    auto session() {
        auto result = std::make_shared<SequenceMediaSession>();
        require(result->prepare(info, draft, draft.editSequences[0].versionId, probe, cancelled, &error), error); return result;
    }
    void unchanged() {
        for (int i = 0; i < originals.size(); ++i)
            require(read(QDir(info.path).filePath(draft.mediaAssets[i].relativePath)) == originals[i], "transition changed original media bytes");
    }
};
void gradedTransition(Fixture& f)
{
    auto& sequence = f.draft.editSequences[0]; const auto saved = sequence;
    for (int i = 0; i < 2; ++i) {
        auto grade = defaultSequenceVideoEffect("colorGrade", 32, id());
        grade.parameters["exposure"].value = i == 0 ? 1 : -1; sequence.videoTracks[0].clips[i].effects = {grade};
    }
    auto session = f.session(); SequenceMltVideoGraph graph;
    require(graph.prepare(session, std::make_shared<std::atomic_bool>(false), &f.error), f.error);
    SequencePictureSnapshot isolated; require(isolated.prepare(f.picture, session, 9, 16, f.cancelled, &f.error), f.error);
    const auto exposed = [](double code, double multiplier) {
        const double v = code / 65535, linear = (v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4)) * multiplier;
        return std::clamp(linear <= .0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1 / 2.4) - .055, 0., 1.) * 65535;
    };
    for (int frame : {9, 10, 12, 15, 11}) {
        SequenceVideoFrame actual, remote; require(graph.readFrame(frame, &actual, &f.error)
            && isolated.readFrame(frame, f.cancelled, &remote, &f.error) && actual.rgba64 == remote.rgba64, f.error);
        const double weight = (frame - 9) / 6.;
        const auto value = exposed(reference(0, frame + 8, 26), 2) * (1 - weight) + exposed(reference(1, frame - 2, 26), .5) * weight;
        require(std::abs(pixel(actual, 26, 15, 0) - std::lround(value)) <= 5, "endpoint grading must precede transition blending");
    }
    require(graph.finish(&f.error), f.error); sequence = saved; f.unchanged();
    std::cout << "PASS independently graded transition endpoints, native pixels, middle frames and format20 worker parity\n";
}
void maskedTransition(Fixture& f)
{
    auto& sequence = f.draft.editSequences[0]; const auto saved = sequence;
    for (int i = 0; i < 2; ++i) {
        auto mask = defaultSequenceVideoEffect("mask", 32, id());
        mask.mask->contours[0].points = i == 0 ? QPolygonF{{0, 0}, {.5, 0}, {.5, 1}, {0, 1}}
            : QPolygonF{{0, 0}, {1, 0}, {1, 1}, {0, 1}};
        const int first = i == 0 ? 17 : 7;
        mask.mask->keys = {{first, "linear", mask.mask->contours}, {first + 6, "hold", mask.mask->contours}};
        auto& last = mask.mask->keys[1].contours[0].points;
        if (i == 0) { last[1].setX(1); last[2].setX(1); } else { last[0].setX(.5); last[3].setX(.5); }
        mask.parameters["opacity"].value = i == 0 ? .5 : .25;
        sequence.videoTracks[0].clips[i].effects = {mask};
    }
    sequence.videoTracks.prepend({id(), "遮罩下层背景", true, {f.clip(2, 0, 0, 24)}});
    auto session = f.session(); SequenceMltVideoGraph graph;
    require(graph.prepare(session, std::make_shared<std::atomic_bool>(false), &f.error), f.error);
    SequencePictureSnapshot isolated; require(isolated.prepare(f.picture, session, 9, 16, f.cancelled, &f.error), f.error);
    for (int frame : {9, 10, 12, 15, 11}) {
        SequenceVideoFrame actual, remote; require(graph.readFrame(frame, &actual, &f.error)
            && isolated.readFrame(frame, f.cancelled, &remote, &f.error) && actual.rgba64 == remote.rgba64, f.error);
        const double progress = (frame - 9) / 6.;
        for (int x : {20, 100, 140}) {
            const double aEdge = (.5 + .5 * progress) * 160, bEdge = .5 * progress * 160;
            if (std::abs(x + .5 - aEdge) < 2 || std::abs(x + .5 - bEdge) < 2) continue;
            const double aa = x + .5 < aEdge ? .5 : 0, ba = x + .5 > bEdge ? .25 : 0;
            const auto background = reference(2, frame, x);
            const auto a = reference(0, frame + 8, x) * aa + background * (1 - aa);
            const auto b = reference(1, frame - 2, x) * ba + background * (1 - ba);
            require(std::abs(pixel(actual, x, 30, 0) - std::lround(a * (1 - progress) + b * progress)) <= 5,
                "mask native keyframes or transparent endpoints lost in transition");
        }
    }
    require(graph.finish(&f.error), f.error); sequence = saved; f.unchanged();
    std::cout << "PASS animated mask transition endpoints, independent lower-layer alpha formula, source handles and format21 worker parity\n";
}
double expected(const QString& style, double a, double b, int position, int x, int y)
{
    const auto progress = (position - 9) / 6.;
    if (style == "black") return progress <= .5 ? a * (1 - 2 * progress) : b * (2 * progress - 1);
    double weight = progress;
    if (style == "wipeRight") weight = std::clamp(progress * 160 - x, 0., 1.);
    if (style == "wipeLeft") weight = std::clamp(progress * 160 - (159 - x), 0., 1.);
    if (style == "wipeDown") weight = std::clamp(progress * 90 - y, 0., 1.);
    if (style == "wipeUp") weight = std::clamp(progress * 90 - (89 - y), 0., 1.);
    return a * (1 - weight) + b * weight;
}
void transitions(Fixture& f)
{
    auto& sequence = f.draft.editSequences[0]; const auto baseline = sequence;
    for (const auto& kind : {"dissolve", "black", "wipeLeft", "wipeRight", "wipeUp", "wipeDown"}) {
        sequence.videoTransitions[0].kind = kind; auto session = f.session(); auto cancel = std::make_shared<std::atomic_bool>(false);
        SequenceMltVideoGraph graph; require(graph.prepare(session, cancel, &f.error), f.error);
        for (int frame : {8, 9, 10, 12, 14, 15, 16, 13, 11}) {
            SequenceVideoFrame result; require(graph.readFrame(frame, &result, &f.error), f.error);
            for (const auto p : {QPoint(0, 0), QPoint(26, 15), QPoint(79, 44), QPoint(106, 59), QPoint(159, 89)}) {
                const auto a = reference(0, frame + 8, p.x()), b = reference(1, frame - 2, p.x());
                const auto value = frame < 9 ? a : frame >= 16 ? b : expected(kind, a, b, frame, p.x(), p.y());
                for (int c = 0; c < 3; ++c) require(std::abs(pixel(result, p.x(), p.y(), c) - std::lround(value)) <= 4,
                    QString("%1 at %2/%3,%4 channel%5 expected%6 actual%7").arg(kind).arg(frame).arg(p.x()).arg(p.y()).arg(c).arg(value).arg(pixel(result, p.x(), p.y(), c)));
                require(pixel(result, p.x(), p.y(), 3) == 65535, "transition alpha");
            }
        }
        SequencePictureSnapshot isolated;
        require(isolated.prepare(f.picture, session, 9, 16, f.cancelled, &f.error), f.error);
        for (int frame = 9; frame < 16; ++frame) {
            SequenceVideoFrame received, direct;
            require(isolated.readFrame(frame, f.cancelled, &received, &f.error) && graph.readFrame(frame, &direct, &f.error)
                && received.rgba64 == direct.rgba64, "format19 worker mismatch: " + f.error);
        }
        require(graph.finish(&f.error), f.error);
    }
    sequence = baseline; f.unchanged();
    std::cout << "PASS actual dissolve, black and four wipes; independent source/pixel oracle, random seeks, native handles and format19 worker equality\n";
}
void layersAndFades(Fixture& f)
{
    auto& s = f.draft.editSequences[0]; const auto baseline = s;
    auto& clips = s.videoTracks[0].clips;
    for (int i = 0; i < 2; ++i) {
        auto effect = defaultSequenceVideoEffect("composite", 32, id()); effect.parameters["opacity"].value = i ? .25 : .5;
        clips[i].effects = {effect};
    }
    auto transform = defaultSequenceVideoEffect("transform", 32, id());
    transform.parameters["scaleX"].value = .5; transform.parameters["scaleY"].value = .5; transform.parameters["x"].value = .25;
    clips[0].effects.prepend(transform);
    s.videoTracks.prepend({id(), "底层", true, {f.clip(2, 0, 0, 24)}});
    s.videoTracks.append({id(), "顶层", true, {f.clip(2, 11, 25, 27)}});
    for (int mode = 0; mode < 3; ++mode) {
        s.videoTracks[1].clips[0].effects[0].enabled = mode != 1;
        s.videoTracks[1].clips[0].effects[1].enabled = mode != 2;
        SequenceMltVideoGraph graph; require(graph.prepare(f.session(), std::make_shared<std::atomic_bool>(false), &f.error), f.error);
        for (int frame = 9; frame < 16; ++frame) {
            SequenceVideoFrame result; require(graph.readFrame(frame, &result, &f.error), f.error);
            for (int x : {30, 130}) {
                const auto lower = reference(2, frame, x), opacity = mode == 2 ? 1. : .5;
                const int sourceX = mode == 1 ? x : (x - 80) * 2;
                const auto a = sourceX < 0 ? lower : reference(0, frame + 8, sourceX) * opacity + lower * (1 - opacity);
                const auto b = reference(1, frame - 2, x) / 4 + lower * .75;
                const auto value = frame == 11 || frame == 12 ? reference(2, frame + 14, x) : expected("dissolve", a, b, frame, x, 45);
                require(std::abs(pixel(result, x, 45, 0) - std::lround(value)) <= 4, "transition lost independent transform/opacity or track layering");
            }
        }
        require(graph.finish(&f.error), f.error);
    }
    s = baseline;
    const auto pair = s.videoTransitions[0];
    auto in = pair, out = pair; in.id = id(); out.id = id();
    in.leftClipId.clear(); in.rightClipId = pair.leftClipId; in.before = {0, 1}; in.after = frameBoundary(4, s.frameRate);
    out.leftClipId = pair.rightClipId; out.rightClipId.clear(); out.before = frameBoundary(4, s.frameRate); out.after = {0, 1};
    s.videoTransitions = {in, out};
    for (bool enabled : {true, false}) {
        for (auto& value : s.videoTransitions) value.enabled = enabled;
        SequenceMltVideoGraph fades; require(fades.prepare(f.session(), std::make_shared<std::atomic_bool>(false), &f.error), f.error);
        for (int frame : {0, 1, 3, 20, 22, 23}) {
            SequenceVideoFrame result; require(fades.readFrame(frame, &result, &f.error), f.error);
            const double value = frame < 12 ? reference(0, frame + 8, 20) : reference(1, frame - 2, 20);
            const double weight = !enabled ? 1 : frame < 4 ? frame / 3. : (23 - frame) / 3.;
            require(std::abs(pixel(result, 20, 45, 0) - std::lround(value * weight)) <= 4, "fade/disabled restoration changed pixels");
        }
        require(fades.finish(&f.error), f.error);
    }
    s = baseline; f.unchanged();
    std::cout << "PASS independent endpoint position/scale/opacity and toggles, lower/upper tracks, fade endpoints/intermediate frames and disabled restoration\n";
}
void failures(Fixture& f)
{
    const auto saved = f.draft.editSequences[0]; auto session = f.session(); SequenceRenderSnapshot snapshot;
    require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    for (int scenario = 0; scenario < 3; ++scenario) {
        auto bad = snapshot;
        if (scenario == 0) { auto duplicate = bad.sequence.videoTransitions[0]; duplicate.id = id(); bad.sequence.videoTransitions.append(duplicate); }
        if (scenario == 1) bad.sequence.videoTracks[0].clips[1].startFrame++;
        if (scenario == 2) { // 前段已用到原素材末尾，叠化还要读出点之后的真实帧。
            bad.sequence.videoTracks[0].clips[0].sourceIn = 20; bad.sequence.videoTracks[0].clips[0].sourceOut = 32;
        }
        SequenceMltVideoGraph rejected;
        require(!rejected.prepare(bad, std::make_shared<std::atomic_bool>(false), &f.error) && !f.error.isEmpty(), "invalid transition rendered");
    }
    auto cancel = std::make_shared<std::atomic_bool>(false); SequenceMltVideoGraph graph;
    require(graph.prepare(session, cancel, &f.error), f.error); *cancel = true;
    SequenceVideoFrame unchanged; unchanged.position = -77;
    require(!graph.readFrame(12, &unchanged, &f.error) && unchanged.position == -77, "cancelled transition replaced receiver");
    require(f.draft.editSequences[0] == saved, "render changed saved transition"); f.unchanged();
    std::cout << "PASS overlapping/unresolved/insufficient-handle refusal, cancellation and source/saved-data preservation\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        require(app.arguments().size() == 4 && mlt_factory_init(std::getenv("MLT_REPOSITORY")), "worker paths / MLT init");
        struct Close { ~Close() { mlt_factory_close(); } } close;
        Fixture f(app.arguments()); transitions(f); layersAndFades(f); gradedTransition(f); maskedTransition(f); failures(f); return 0;
    } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
