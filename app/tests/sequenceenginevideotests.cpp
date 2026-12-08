#include "../src/project/sequencesyncplan.h"
#include "../src/media/sequencemltvideograph.h"
#include "../src/media/sequencemltaudiograph.h"
#include "wavefixture.h"
#include "../src/media/sequencevideocolor.h"
#include "../src/media/sequencepicturesnapshot.h"
#include "../src/media/sequencepicturerender.h"
#include "../src/media/mediaworkerclient.h"
#include "../src/project/shotmediaasset.h"
#include "../src/project/sequencecut.h"
#include "../src/project/sequenceassembly.h"
#include "../src/project/sequencefineedit.h"
#include "../src/project/sequencevideoretimeplan.h"
#include "../src/project/projectrepository.h"
#include "../src/project/projectpackageservice.h"
#include <Mlt.h>
#include <QCoreApplication>
#include <QDir>
#include <QDirIterator>
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QProcess>
#include <QPoint>
#include <QRect>
#include <QTemporaryDir>
#include <QUuid>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <cmath>
#include <chrono>
#include <iostream>
#include <random>
#include <source_location>
#include <stdexcept>
#include <thread>

using namespace sceneforge;
using namespace sceneforge::media;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& message, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + message).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void write(const QString& path, const QByteArray& bytes)
{ QFile f(path); require(f.open(QIODevice::WriteOnly) && f.write(bytes) == bytes.size(), "write fixture"); }
QByteArray read(const QString& path)
{ QFile f(path); require(f.open(QIODevice::ReadOnly), "read fixture " + path); return f.readAll(); }
void command(const QString& executable, const QStringList& args)
{
    QProcess child; child.start(executable, QStringList{"-nostdin", "-hide_banner", "-v", "error", "-n"} + args);
    const bool success = child.waitForStarted(5000) && child.waitForFinished(30000) && child.exitStatus() == QProcess::NormalExit && child.exitCode() == 0;
    require(success, "encode/decode: " + QString::fromUtf8(child.readAllStandardError()) + " " + args.join(' '));
}
struct Input {
    MediaAssetDraft asset;
    DecodedStreamProbe probe;
    QString kind;
    QByteArray raw;
};
struct Fixture {
    QTemporaryDir root;
    ProjectInfo project;
    ProjectDraft draft;
    QList<Input> inputs;
    QString worker, ffmpeg, error;
    std::atomic_bool cancelled{false};
    Fixture(QString workerPath, QString ffmpegPath) : worker(std::move(workerPath)), ffmpeg(std::move(ffmpegPath)) {
        require(root.isValid(), "fixture directory"); project.id = id(); project.path = root.path();
        EpisodeDraft episode; episode.id = id(); draft.episodes.append(episode);
    }
    void input(const QString& kind, int width, int height, bool compressed, FrameRate rate, bool exactRate = true) {
        const auto index = inputs.size(); const bool tenBit = !compressed;
        QByteArray raw;
        for (int frame = 0; frame < 18; ++frame) {
            const int bytes = tenBit ? 2 : 1;
            QByteArray pixels(width * height * 3 / 2 * bytes, '\0');
            for (int y = 0; y < height; ++y) for (int x = 0; x < width; ++x) {
                const int code = 144 + frame * 24 + int(index) * 64 + (x < width / 2 ? -32 : 32);
                if (tenBit) qToLittleEndian<quint16>(code, pixels.data() + (y * width + x) * 2);
                else pixels[y * width + x] = char(code / 4);
            }
            for (int plane = 0; plane < 2; ++plane) {
                const int code = plane == 0 ? 512 + (index % 2 ? -36 : 42) + frame : 532 - frame * 2;
                for (int i = 0; i < width * height / 4; ++i) {
                    const auto offset = width * height + plane * width * height / 4 + i;
                    if (tenBit) qToLittleEndian<quint16>(code, pixels.data() + offset * 2);
                    else pixels[offset] = char(code / 4);
                }
            }
            raw += pixels;
        }
        const auto rawPath = root.filePath(QString("%1.yuv").arg(index)); write(rawPath, raw);
        const auto path = root.filePath(QString("画面 %1.").arg(index) + (compressed ? "mp4" : "mkv"));
        QStringList args;
        if (compressed) args = {"-f", "lavfi", "-i", "anullsrc=r=48000:cl=mono"};
        args += QStringList{"-f", "rawvideo", "-pix_fmt", tenBit ? "yuv420p10le" : "yuv420p", "-s", QString("%1x%2").arg(width).arg(height),
            "-r", QString("%1/%2").arg(rate.numerator).arg(rate.denominator), "-i", rawPath};
        if (compressed) args += QStringList{"-map", "0:a:0", "-map", "1:v:0", "-c:a", "aac", "-shortest"};
        else args += QStringList{"-an"};
        const QString matrix = kind == "sdr" ? "bt709" : "bt2020nc", primaries = kind == "sdr" ? "bt709" : "bt2020";
        const QString transfer = kind == "sdr" ? "bt709" : kind == "pq" ? "smpte2084" : "arib-std-b67";
        args += QStringList{"-vf", "setsar=1,setfield=prog,setparams=range=limited:color_primaries=" + primaries + ":color_trc=" + transfer + ":colorspace=" + matrix,
            "-c:v", compressed ? (index == 4 ? "libopenh264" : "mpeg4") : "ffv1", "-threads", "2",
            "-color_range", "tv", "-colorspace", matrix, "-color_primaries", primaries, "-color_trc", transfer, "-chroma_sample_location", "left"};
        if (compressed) args += index == 4 ? QStringList{"-b:v", "2000k", "-g", "6"} : QStringList{"-q:v", "2", "-bf", "2", "-g", "6"};
        else args += QStringList{"-level", "3"};
        args += path; command(ffmpeg, args);
        Input input; input.kind = kind;
        require(storeShotMediaAsset(project.path, path, "video", &input.asset, &error), error);
        const int stream = compressed ? 1 : 0;
        require(probeMediaInWorker(worker, {QDir(project.path).filePath(input.asset.relativePath), input.asset.sha256, input.asset.fileSize, stream},
            cancelled, &input.probe, &error), error);
        require(input.probe.frameCount == 18 && (!exactRate || input.probe.frameRate == rate) && input.probe.constantFrameRate,
            "actual video frame timing differs source=" + QString::number(index) + " " + QString::fromUtf8(QJsonDocument(decodedProbeJson(input.probe)).toJson(QJsonDocument::Compact)));
        SequenceDisplayInput display;
        const bool supported = sequenceVideoDisplayInput(input.probe, &display, &error);
        require(supported, error + " source=" + QString::number(index) + " " + QString::fromUtf8(QJsonDocument(input.probe.attributes).toJson(QJsonDocument::Compact)));
        const auto reference = root.filePath(QString("reference%1.yuv").arg(index));
        command(ffmpeg, {"-i", path, "-map", QString("0:%1").arg(stream), "-pix_fmt", "yuv420p10le", "-f", "rawvideo", reference});
        input.raw = read(reference); require(input.raw.size() == width * height * 3 * 18, "independent decoded frame count changed");
        draft.mediaAssets.append(input.asset); inputs.append(input);
    }
    SequenceVideoClip clip(int index, int start, int sourceIn, int sourceOut) {
        const auto& input = inputs[index]; SequenceVideoClip clip; clip.id = id();
        clip.source = {input.asset.id, input.asset.sha256, input.probe.revisionId, input.probe.streamIndex};
        clip.sourceRate = input.probe.frameRate; clip.sourceFrameCount = input.probe.frameCount;
        clip.startFrame = start; clip.sourceIn = sourceIn; clip.sourceOut = sourceOut; return clip;
    }
    void sequence() {
        EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
        sequence.episodeId = draft.episodes[0].id; sequence.name = "实际画面"; sequence.language = "中文";
        sequence.width = 320; sequence.height = 180; sequence.frameRate = inputs[0].probe.frameRate;
        sequence.videoTracks = {{id(), "底层镜头", true, {clip(1, 14, 7, 11), clip(0, 2, 3, 11)}},
            {id(), "上层镜头", true, {clip(2, 6, 1, 5), clip(3, 11, 3, 9)}},
            {id(), "H.264 镜头", true, {clip(4, 4, 3, 5)}},
            {id(), "隐藏", false, {clip(0, 0, 0, 18)}}};
        draft.editSequences = {sequence};
    }
    std::shared_ptr<SequenceMediaSession> prepare() {
        auto session = std::make_shared<SequenceMediaSession>();
        require(session->prepare(project, draft, draft.editSequences[0].versionId, worker, cancelled, &error), error); return session;
    }
};
std::array<int, 3> reference(const Input& input, int frame, int x, int y)
{
    const auto& probe = input.probe; const auto planeSize = probe.width * probe.height;
    const auto* raw = input.raw.constData() + frame * planeSize * 3;
    const double luma = (qFromLittleEndian<quint16>(raw + (y * probe.width + x) * 2) - 64) / 876.;
    const int chroma = (y / 2 * (probe.width / 2) + x / 2) * 2;
    const double u = (qFromLittleEndian<quint16>(raw + planeSize * 2 + chroma) - 512) / 896.;
    const double v = (qFromLittleEndian<quint16>(raw + planeSize * 5 / 2 + chroma) - 512) / 896.;
    const double kr = input.kind == "sdr" ? .2126 : .2627, kb = input.kind == "sdr" ? .0722 : .0593;
    const double red = luma + 2 * (1 - kr) * v, blue = luma + 2 * (1 - kb) * u;
    std::array<double, 3> linear{red, (luma - kr * red - kb * blue) / (1 - kr - kb), blue};
    for (auto& value : linear) {
        const double encoded = std::max(0., value);
        if (input.kind == "sdr") value = std::pow(encoded, 2.4);
        else if (input.kind == "pq") {
            const auto p = std::pow(encoded, 32. / 2523.);
            value = std::pow(std::max(0., p - 3424. / 4096.) / (2413. / 128. - 2392. / 128. * p), 16384. / 2610.) * 100.;
        } else {
            const double a = .17883277, b = 1 - 4 * a, c = .5 - a * std::log(4 * a);
            value = encoded <= .5 ? encoded * encoded / 3 : (std::exp((encoded - c) / a) + b) / 12;
        }
    }
    if (input.kind == "hlg") {
        const double luma = .2627 * linear[0] + .6780 * linear[1] + .0593 * linear[2];
        for (auto& value : linear) value *= std::pow(std::max(0., luma), .2) * 10.;
    }
    if (input.kind != "sdr") {
        // 独立 CIE/D65 原色矩阵：BT.2020 线性 RGB → Rec.709 线性 RGB。
        const auto source = linear;
        const double matrix[3][3]{{1.660491002108434, -.587641138788549, -.072849863319884},
            {-.124550474521591, 1.132899897125960, -.008349422604369},
            {-.018150763354905, -.100578898008007, 1.118729661362912}};
        for (int row = 0; row < 3; ++row) linear[row] = matrix[row][0] * source[0] + matrix[row][1] * source[1] + matrix[row][2] * source[2];
        const auto signal = std::max(1e-6, *std::max_element(linear.begin(), linear.end()));
        for (auto& value : linear) value *= 1.1 / (signal + 1);
    }
    std::array<int, 3> result;
    for (int c = 0; c < 3; ++c) {
        const double value = std::max(0., linear[c]);
        const double srgb = value <= .0031308 ? 12.92 * value : 1.055 * std::pow(value, 1 / 2.4) - .055;
        result[c] = int(std::lround(std::clamp(srgb, 0., 1.) * 65535));
    }
    return result;
}
void render(Fixture& f)
{
    auto session = f.prepare(); auto cancel = std::make_shared<std::atomic_bool>(false); SequenceMltVideoGraph graph;
    require(graph.prepare(session, cancel, &f.error), f.error); require(graph.frameCount() == 18, "incorrect sequence length");
    QList<int> positions; for (int i = 0; i < 18; ++i) positions.append(i);
    auto random = positions; std::mt19937 engine(50051); std::shuffle(random.begin(), random.end(), engine); positions += random; positions += random;
    int maximumError = 0; QList<QByteArray> pictures(18);
    const int width = f.draft.editSequences[0].width, height = f.draft.editSequences[0].height;
    for (int position : positions) {
        const SequenceVideoClip* selected = nullptr;
        for (const auto& track : f.draft.editSequences[0].videoTracks) if (track.visible)
            for (const auto& clip : track.clips) if (position >= clip.startFrame && position < clip.startFrame + clip.sourceOut - clip.sourceIn) selected = &clip;
        const Input* input = nullptr;
        if (selected) for (const auto& item : f.inputs) if (item.asset.id == selected->source.assetId) input = &item;
        SequenceVideoFrame frame; require(graph.readFrame(position, &frame, &f.error), f.error + " at " + QString::number(position));
        require(frame.position == position && frame.width == width && frame.height == height && frame.rgba64.size() == width * height * 8, "actual frame identity or extent mismatch");
        if (pictures[position].isEmpty()) pictures[position] = frame.rgba64;
        else require(pictures[position] == frame.rgba64, "random/repeated seek changed actual pixels");
        for (const auto point : {QPoint(0, 0), QPoint(width - 1, height - 1), QPoint(width / 4, height / 2), QPoint(width * 3 / 4, height / 2), QPoint(width / 4, 1), QPoint(width / 4, height - 2)}) {
            std::array<int, 3> expected{0, 0, 0};
            if (input) {
                const auto& p = input->probe;
                const double scale = std::min(double(width) / p.width, double(height) / p.height);
                const int fitWidth = int(std::lround(p.width * scale)), fitHeight = int(std::lround(p.height * scale));
                const int left = (width - fitWidth) / 2, top = (height - fitHeight) / 2;
                if (point.x() >= left && point.x() < left + fitWidth && point.y() >= top && point.y() < top + fitHeight)
                    expected = reference(*input, int(selected->sourceIn + position - selected->startFrame),
                        std::clamp(int((point.x() - left) / scale), 0, p.width - 1), std::clamp(int((point.y() - top) / scale), 0, p.height - 1));
            }
            const auto* pixel = frame.rgba64.constData() + (point.y() * width + point.x()) * 8;
            for (int c = 0; c < 3; ++c) maximumError = std::max(maximumError, std::abs(int(qFromLittleEndian<quint16>(pixel + c * 2)) - expected[c]));
            require(qFromLittleEndian<quint16>(pixel + 6) == 65535, "opaque sequence returned unexpected alpha");
            require(maximumError <= 3, QString("pixel differs at frame=%1 point=%2,%3 expected=%4 actual=%5 max=%6")
                .arg(position).arg(point.x()).arg(point.y()).arg(expected[0]).arg(qFromLittleEndian<quint16>(pixel)).arg(maximumError));
        }
    }
    require(graph.finish(&f.error), f.error);
    SequenceVideoFrame unchanged; unchanged.position = -77;
    require(!graph.readFrame(0, &unchanged, &f.error) && unchanged.position == -77 && !graph.finish(&f.error), "finished video graph resumed");
    std::cout << "PASS actual multishot graph, different sizes, selected stream 1, trims/gaps/hidden/top track, 54 ordered/random/repeat frames; max_code_error=" << maximumError << " rate=" << f.inputs[0].probe.frameRate.numerator << "/" << f.inputs[0].probe.frameRate.denominator << " extent=" << width << "x" << height << '\n';
}
void retimedFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences;
    auto& sequence = f.draft.editSequences[0]; sequence.frameRate = {50, 1};
    sequence.width = 320; sequence.height = 180; sequence.audioTracks.clear();
    sequence.videoTracks = {{id(), "实际变速来源", true, {f.clip(0, 2, 3, 15)}}};
    const auto baseline = sequence; const auto sourcePath = QDir(f.project.path).filePath(f.inputs[0].asset.relativePath);
    const auto originalBytes = read(sourcePath);
    struct Scenario { PlaybackSpeed speed; bool reverse; qint64 freeze; bool effect; };
    for (const auto scenario : {Scenario{{3, 2}, false, -1, false}, Scenario{{3, 2}, true, -1, false},
        Scenario{{1, 2}, false, -1, true}, Scenario{{1, 1}, false, 7, false}}) {
        const auto& clip = baseline.videoTracks[0].clips[0]; SequenceVideoRetimePlan plan;
        require(planSequenceVideoRetime(baseline, {clip.id, 3, 15, scenario.speed, scenario.reverse, scenario.freeze,
            scenario.freeze >= 0 ? 17 : 0}, &plan, &f.error), f.error);
        sequence = plan.sequence;
        if (scenario.effect) {
            auto effect = defaultSequenceVideoEffect("transform", 18, id()); effect.parameters["rotation"].value = 180;
            sequence.videoTracks[0].clips[0].effects = {effect};
        }
        auto session = f.prepare(); auto cancelled = std::make_shared<std::atomic_bool>(false); SequenceMltVideoGraph graph;
        require(graph.prepare(session, cancelled, &f.error), f.error);
        const qint64 n = 12LL * 1001 * 50 * scenario.speed.denominator, d = 24000LL * scenario.speed.numerator;
        const qint64 expectedFrames = scenario.freeze >= 0 ? 17 : (n + d - 1) / d;
        require(graph.frameCount() == 2 + expectedFrames, "actual retimed duration changed");
        SequencePictureSnapshot isolated;
        require(isolated.prepare(worker, session, 2, graph.frameCount(), f.cancelled, &f.error), f.error);
        for (qint64 offset = expectedFrames - 1; offset >= 0; --offset) {
            const qint64 mapped = offset * 24000 * scenario.speed.numerator / (50050LL * scenario.speed.denominator);
            const int native = int(scenario.freeze >= 0 ? scenario.freeze
                : scenario.reverse ? std::max<qint64>(3, 14 - mapped) : std::min<qint64>(14, 3 + mapped));
            SequenceVideoFrame picture, remote;
            require(graph.readFrame(2 + offset, &picture, &f.error)
                && isolated.readFrame(2 + offset, f.cancelled, &remote, &f.error) && picture.rgba64 == remote.rgba64, f.error);
            for (const int x : {80, 240}) {
                const auto expected = reference(f.inputs[0], native, scenario.effect ? 319 - x : x, scenario.effect ? 89 : 90);
                const auto* pixel = picture.rgba64.constData() + (90 * picture.width + x) * 8;
                for (int channel = 0; channel < 3; ++channel)
                    require(std::abs(qFromLittleEndian<quint16>(pixel + channel * 2) - expected[channel]) <= 260,
                        "retimed actual pixels disagree with independent native source formula");
            }
        }
        require(graph.finish(&f.error) && isolated.verifySources(f.cancelled, &f.error), f.error);
    }
    require(read(sourcePath) == originalBytes, "retiming modified original media"); f.draft.editSequences = saved;
    std::cout << "PASS actual fast/slow/reverse/freeze frames, mixed-rate independent source pixels, effect composition, format18 worker and original protection\n";
}
void effectsFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences;
    auto& sequence = f.draft.editSequences[0]; sequence.frameRate = {25, 1}; sequence.width = 320; sequence.height = 180;
    sequence.audioTracks.clear(); const auto base = f.clip(0, 3, 1, 17); auto top = base; top.id = id();
    auto transform = defaultSequenceVideoEffect("transform", top.sourceFrameCount, id());
    transform.parameters["scaleX"].value = -1; transform.parameters["x"].value = .25;
    auto blend = defaultSequenceVideoEffect("composite", top.sourceFrameCount, id());
    blend.parameters["opacity"].keys = {{1, 0, "linear"}, {16, 1, "linear"}};
    top.effects = {transform, blend};
    sequence.videoTracks = {{id(), "下层原画", true, {base}}, {id(), "变换与透明度", true, {top}}};
    auto session = f.prepare(); auto cancelled = std::make_shared<std::atomic_bool>(false); SequenceMltVideoGraph graph;
    require(graph.prepare(session, cancelled, &f.error), f.error);
    SequencePictureSnapshot isolated;
    require(isolated.prepare(worker, session, 3, 14, f.cancelled, &f.error), f.error);
    for (int frame : {3, 7, 13, 5, 11, 7}) {
        const int native = 1 + int(qint64(frame - 3) * f.inputs[0].probe.frameRate.numerator / (25LL * f.inputs[0].probe.frameRate.denominator));
        const double opacity = double(native - 1) / 15;
        SequenceVideoFrame actual, remote; require(graph.readFrame(frame, &actual, &f.error) && isolated.readFrame(frame, f.cancelled, &remote, &f.error), f.error);
        require(actual.rgba64 == remote.rgba64, "effect worker and graph disagree");
        for (const auto point : {QPoint(40, 90), QPoint(240, 90)}) {
            const auto background = reference(f.inputs[0], native, point.x(), point.y());
            const auto foreground = point.x() < 80 ? background : reference(f.inputs[0], native, 399 - point.x(), point.y());
            const auto* pixel = actual.rgba64.constData() + (point.y() * 320 + point.x()) * 8;
            for (int c = 0; c < 3; ++c) {
                const auto expected = point.x() < 80 ? background[c] : std::lround(background[c] * (1 - opacity) + foreground[c] * opacity);
                require(std::abs(qFromLittleEndian<quint16>(pixel + 2 * c) - expected) <= 260, "actual source transform/alpha differs independent pixel formula");
            }
        }
    }
    require(graph.finish(&f.error), f.error);
    for (auto& effect : sequence.videoTracks[1].clips[0].effects) effect.enabled = false;
    auto disabled = f.prepare(); SequenceMltVideoGraph restored; require(restored.prepare(disabled, cancelled, &f.error), f.error);
    SequenceVideoFrame picture; require(restored.readFrame(7, &picture, &f.error), f.error);
    const int native = 1 + int(4LL * f.inputs[0].probe.frameRate.numerator / (25LL * f.inputs[0].probe.frameRate.denominator));
    const auto expected = reference(f.inputs[0], native, 240, 90);
    const auto* pixel = picture.rgba64.constData() + (90 * 320 + 240) * 8;
    for (int c = 0; c < 3; ++c) require(std::abs(int(qFromLittleEndian<quint16>(pixel + c * 2)) - expected[c]) <= 3, "disabled effects did not restore source");
    require(restored.finish(&f.error), f.error); f.draft.editSequences = saved;
    std::cout << "PASS actual mixed-rate effects, independent transformed-source pixels and interpolated alpha, ordered/random worker frames and disabled restoration\n";
}
void gradedFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences;
    for (int input = 0; input < 3; ++input) {
        auto& sequence = f.draft.editSequences[0]; const auto& source = f.inputs[input];
        sequence.frameRate = source.probe.frameRate; sequence.width = source.probe.width; sequence.height = source.probe.height;
        sequence.audioTracks.clear(); auto clip = f.clip(input, 2, 3, 15);
        auto grade = defaultSequenceVideoEffect("colorGrade", clip.sourceFrameCount, id());
        grade.parameters["exposure"].keys = {{3, -1, "linear"}, {13, 1, "hold"}}; grade.parameters["strength"].value = .75;
        clip.effects = {grade}; sequence.videoTracks = {{id(), "实际调色来源", true, {clip}}};
        auto session = f.prepare(); SequenceMltVideoGraph graph;
        require(graph.prepare(session, std::make_shared<std::atomic_bool>(false), &f.error), f.error);
        SequencePictureSnapshot isolated; require(isolated.prepare(worker, session, 2, 14, f.cancelled, &f.error), f.error);
        for (int position : {2, 5, 8, 11, 13, 5}) {
            SequenceVideoFrame actual, remote;
            require(graph.readFrame(position, &actual, &f.error) && isolated.readFrame(position, f.cancelled, &remote, &f.error)
                && actual.rgba64 == remote.rgba64, "format20 worker grade differs: " + f.error);
            const int native = position + 1, x = source.probe.width / 4, y = source.probe.height / 2;
            const auto converted = reference(source, native, x, y);
            const double exposure = std::min(1., -1 + (native - 3) / 5.);
            const auto* pixel = actual.rgba64.constData() + (y * actual.width + x) * 8;
            for (int c = 0; c < 3; ++c) {
                const double encoded = converted[c] / 65535.;
                const double linear = (encoded <= .04045 ? encoded / 12.92 : std::pow((encoded + .055) / 1.055, 2.4)) * std::pow(2., exposure);
                const double graded = std::clamp(linear <= .0031308 ? linear * 12.92 : 1.055 * std::pow(linear, 1 / 2.4) - .055, 0., 1.);
                const auto expected = std::lround((encoded * .25 + graded * .75) * 65535);
                require(std::abs(int(qFromLittleEndian<quint16>(pixel + c * 2)) - expected) <= 5,
                    QString("%1 grade pixel differs at frame %2 channel %3").arg(source.kind).arg(position).arg(c));
            }
        }
        require(graph.finish(&f.error), f.error);
    }
    f.draft.editSequences = saved;
    std::cout << "PASS actual SDR/PQ/HLG display conversion followed by native-keyframe exposure/strength, independent pixels and format20 worker parity\n";
}
void maskedFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences; auto& sequence = f.draft.editSequences[0];
    const auto& source = f.inputs[0]; sequence.frameRate = source.probe.frameRate;
    sequence.width = source.probe.width; sequence.height = source.probe.height; sequence.audioTracks.clear();
    auto clip = f.clip(0, 2, 3, 15); auto mask = defaultSequenceVideoEffect("mask", clip.sourceFrameCount, id());
    mask.mask->contours[0].points = {{0, 0}, {.5, 0}, {.5, 1}, {0, 1}};
    mask.mask->keys = {{3, "linear", mask.mask->contours}, {13, "hold", mask.mask->contours}};
    for (auto& point : mask.mask->keys[1].contours[0].points) point += QPointF(.5, 0);
    mask.parameters["opacity"].value = .5;
    auto grade = defaultSequenceVideoEffect("colorGrade", clip.sourceFrameCount, id()); grade.parameters["exposure"].value = 1;
    clip.effects = {grade, mask};
    sequence.videoTracks = {{id(), "底层原件", true, {f.clip(0, 2, 0, 12)}}, {id(), "调色后遮罩", true, {clip}}};
    for (bool enabled : {true, false}) {
        sequence.videoTracks[1].clips[0].effects[1].enabled = enabled;
        auto session = f.prepare(); SequenceMltVideoGraph graph;
        require(graph.prepare(session, std::make_shared<std::atomic_bool>(false), &f.error), f.error);
        SequencePictureSnapshot isolated; require(isolated.prepare(worker, session, 2, 14, f.cancelled, &f.error), f.error);
        for (int position : {2, 5, 8, 11, 13, 5}) {
            SequenceVideoFrame actual, remote;
            require(graph.readFrame(position, &actual, &f.error) && isolated.readFrame(position, f.cancelled, &remote, &f.error)
                && actual.rgba64 == remote.rgba64, "format21 worker mask differs: " + f.error);
            const int native = position + 1, y = source.probe.height / 2;
            const double left = std::min(.5, (native - 3) / 20.);
            for (int x : {20, 100, 220, 300}) {
                const double px = (x + .5) / source.probe.width;
                if (std::abs(px - left) < .02 || std::abs(px - left - .5) < .02) continue;
                const double alpha = !enabled ? 1 : px > left && px < left + .5 ? .5 : 0;
                const auto foreground = reference(source, native, x, y), background = reference(source, position - 2, x, y);
                const auto* pixel = actual.rgba64.constData() + (y * actual.width + x) * 8;
                for (int channel = 0; channel < 3; ++channel) {
                    const double v = foreground[channel] / 65535.;
                    const double linear = (v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4)) * 2;
                    const double graded = std::clamp(linear <= .0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1 / 2.4) - .055, 0., 1.) * 65535;
                    const auto expected = std::lround(graded * alpha + background[channel] * (1 - alpha));
                    require(std::abs(int(qFromLittleEndian<quint16>(pixel + channel * 2)) - expected) <= 6, "animated mask lost native position, background or independent grade");
                }
            }
        }
        require(graph.finish(&f.error), f.error);
    }
    f.draft.editSequences = saved;
    std::cout << "PASS actual format21 animated mask over background, independent grade/pixel formula, isolated worker and disabling only mask\n";
}
void chromaKeyFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences; auto& sequence = f.draft.editSequences[0];
    const auto& source = f.inputs[0]; sequence.frameRate = source.probe.frameRate;
    sequence.width = source.probe.width; sequence.height = source.probe.height; sequence.audioTracks.clear();
    auto clip = f.clip(0, 2, 3, 15); auto key = defaultSequenceVideoEffect("chromaKey", clip.sourceFrameCount, id());
    const auto sampled = reference(source, 3, 20, source.probe.height / 2);
    for (int c = 0; c < 3; ++c) key.parameters[QStringList{"keyRed", "keyGreen", "keyBlue"}[c]].value = sampled[c] / 65535.;
    key.parameters["similarity"].value = .03; key.parameters["softness"].value = .12;
    key.parameters["strength"].keys = {{3, 0, "linear"}, {13, 1, "hold"}};
    clip.effects = {key};
    sequence.videoTracks = {{id(), "背景", true, {f.clip(0, 2, 0, 12)}}, {id(), "色键前景", true, {clip}}};
    for (bool enabled : {true, false}) {
        sequence.videoTracks[1].clips[0].effects[0].enabled = enabled;
        auto session = f.prepare(); SequenceMltVideoGraph graph;
        require(graph.prepare(session, std::make_shared<std::atomic_bool>(false), &f.error), f.error);
        SequencePictureSnapshot isolated; require(isolated.prepare(worker, session, 2, 14, f.cancelled, &f.error), f.error);
        for (int position : {2, 5, 8, 11, 13, 5}) {
            SequenceVideoFrame actual, remote;
            require(graph.readFrame(position, &actual, &f.error) && isolated.readFrame(position, f.cancelled, &remote, &f.error)
                && actual.rgba64 == remote.rgba64, "format22 worker key differs: " + f.error);
            const int native = position + 1, y = source.probe.height / 2;
            for (int x : {20, 100, 220, 300}) {
                const auto foreground = reference(source, native, x, y), background = reference(source, position - 2, x, y);
                double squared = 0;
                for (int c = 0; c < 3; ++c) squared += std::pow((foreground[c] - sampled[c]) / 65535., 2);
                const double distance = std::sqrt(squared / 3.);
                const double t = std::clamp((distance - .03) / .12, 0., 1.);
                const double matte = t * t * (3 - 2 * t);
                const double strength = std::clamp((native - 3) / 10., 0., 1.);
                const double alpha = enabled ? 1 - strength * (1 - matte) : 1;
                const auto* pixel = actual.rgba64.constData() + (y * actual.width + x) * 8;
                // 独立色彩参考加透明度公式，既检查取色变化也检查动画位置，不以另一遍效果调用充当预期。
                for (int c = 0; c < 3; ++c) {
                    const auto expected = std::lround(foreground[c] * alpha + background[c] * (1 - alpha));
                    require(std::abs(int(qFromLittleEndian<quint16>(pixel + c * 2)) - expected) <= 7,
                        "keyed decoded pixels lost native timing, smooth edge or lower background");
                }
            }
        }
        require(graph.finish(&f.error), f.error);
    }
    f.draft.editSequences = saved;
    std::cout << "PASS actual format22 keyed background, native strength animation, independent color/alpha formula, worker parity and disable\n";
}
void filteredFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences; auto& sequence = f.draft.editSequences[0];
    const auto& source = f.inputs[0]; sequence.frameRate = source.probe.frameRate;
    sequence.width = source.probe.width; sequence.height = source.probe.height; sequence.audioTracks.clear();
    auto clip = f.clip(0, 2, 3, 15); sequence.videoTracks = {{id(), "原画面", true, {clip}}};
    auto plainSession = f.prepare(); SequenceMltVideoGraph plain;
    require(plain.prepare(plainSession, std::make_shared<std::atomic_bool>(false), &f.error), f.error);
    QList<QByteArray> originals;
    for (int position = 2; position < 14; ++position) { SequenceVideoFrame frame; require(plain.readFrame(position, &frame, &f.error), f.error); originals.append(frame.rgba64); }
    require(plain.finish(&f.error), f.error);
    for (const auto* kind : {"blur", "sharpen", "grain", "style"}) {
        auto filter = defaultSequenceVideoEffect(kind, clip.sourceFrameCount, id());
        filter.parameters["strength"].keys = {{3, 0, "linear"}, {13, 1, "hold"}};
        if (filter.kind == "sharpen") { filter.parameters["radius"].value = .01; filter.parameters["threshold"].value = 0; }
        sequence.videoTracks[0].clips[0].effects = {filter};
        auto session = f.prepare(); SequenceMltVideoGraph graph;
        require(graph.prepare(session, std::make_shared<std::atomic_bool>(false), &f.error), f.error);
        SequencePictureSnapshot isolated; require(isolated.prepare(worker, session, 2, 14, f.cancelled, &f.error), f.error);
        QByteArray repeated;
        for (int position : {2, 5, 12, 13, 5}) {
            SequenceVideoFrame frame, remote;
            require(graph.readFrame(position, &frame, &f.error) && isolated.readFrame(position, f.cancelled, &remote, &f.error)
                && frame.rgba64 == remote.rgba64, "format23 filter differs in isolated worker: " + filter.kind + f.error);
            if (position == 2) require(frame.rgba64 == originals[0], "zero filter strength changed first native frame");
            if (position == 12) require(frame.rgba64 != originals[10], "filter did not affect decoded footage: " + filter.kind);
            if (position == 5) { if (repeated.isEmpty()) repeated = frame.rgba64; else require(repeated == frame.rgba64, "random filter seek not deterministic"); }
            if (filter.kind == "style") {
                const int x = 200, y = 90; const auto color = reference(source, position + 1, x, y);
                const double gray = .2126 * color[0] + .7152 * color[1] + .0722 * color[2];
                const double strength = std::clamp((position - 2) / 10., 0., 1.);
                const auto* pixel = frame.rgba64.constData() + (y * frame.width + x) * 8;
                for (int c = 0; c < 3; ++c) require(std::abs(int(qFromLittleEndian<quint16>(pixel + c * 2)) - std::lround(std::lerp(double(color[c]), gray, strength))) <= 3,
                    "independent native-frame style formula differs");
            }
        }
        require(graph.finish(&f.error), f.error);
        sequence.videoTracks[0].clips[0].effects[0].enabled = false;
        SequenceMltVideoGraph disabled; require(disabled.prepare(f.prepare(), std::make_shared<std::atomic_bool>(false), &f.error), f.error);
        SequenceVideoFrame restored; require(disabled.readFrame(12, &restored, &f.error) && restored.rgba64 == originals[10], "disabled filter did not restore source");
        require(disabled.finish(&f.error), f.error);
    }
    f.draft.editSequences = saved;
    std::cout << "PASS actual format23 blur/sharpen/grain/style, native keys, independent style formula, random seeks, worker parity and disable\n";
}
void convertedFrames(Fixture& f)
{
    const auto original = f.draft.editSequences;
    for (const int targetRate : {12, 25, 50}) {
        auto& sequence = f.draft.editSequences[0]; sequence.frameRate = {targetRate, 1};
        sequence.width = 320; sequence.height = 180; sequence.audioTracks.clear();
        const auto clip = f.clip(0, 2, 3, 11);
        sequence.videoTracks = {{id(), "不同帧率", true, {clip}}};
        auto session = f.prepare(); auto cancelled = std::make_shared<std::atomic_bool>(false); SequenceMltVideoGraph graph;
        require(graph.prepare(session, cancelled, &f.error), f.error);
        const auto rate = f.inputs[0].probe.frameRate;
        // 独立有理运算验证抽帧/重复、裁剪起点和最后一帧；不调用被测的映射函数。
        const qint64 length = (8LL * targetRate * rate.denominator + rate.numerator - 1) / rate.numerator;
        require(graph.frameCount() == 2 + length, "mixed-rate duration uses native frame count");
        for (qint64 position = graph.frameCount() - 1; position >= 0; --position) {
            SequenceVideoFrame frame; require(graph.readFrame(position, &frame, &f.error), f.error);
            std::array<int, 3> oracle{0, 0, 0};
            if (position >= 2) {
                const int native = std::min<qint64>(10, 3 + (position - 2) * rate.numerator / (qint64(targetRate) * rate.denominator));
                oracle = reference(f.inputs[0], native, 80, 90);
            }
            const auto* pixel = frame.rgba64.constData() + (90 * 320 + 80) * 8;
            for (int channel = 0; channel < 3; ++channel)
                require(std::abs(int(qFromLittleEndian<quint16>(pixel + channel * 2)) - oracle[channel]) <= 3,
                    "mixed-rate pixel differs from independently decoded native frame at " + QString::number(position));
        }
        require(graph.finish(&f.error), f.error);
    }
    f.draft.editSequences = original;
    std::cout << "PASS actual mixed-rate frames at 12/25/50fps, independent source-frame pixels, repeated/dropped frames and native trim\n";
}
void splitFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences;
    auto& sequence = f.draft.editSequences[0]; sequence.frameRate = {50, 1};
    sequence.width = 320; sequence.height = 180; sequence.audioTracks.clear();
    sequence.videoTracks = {{id(), "混合帧率切点", true, {f.clip(0, 2, 3, 11)}}};
    const auto original = sequence; const auto clipId = original.videoTracks[0].clips[0].id;
    auto beforeSession = f.prepare(); SequenceMltVideoGraph before;
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    require(before.prepare(beforeSession, cancelled, &f.error), f.error);
    SequenceCutPlan first, second;
    require(planSequenceCut(original, {"split", clipId, {}, 3}, &first, &f.error), f.error);
    require(planSequenceCut(first.sequence, {"split", first.sequence.videoTracks[0].clips[1].id, {}, 7}, &second, &f.error), f.error);
    f.draft.editSequences[0] = second.sequence;
    auto afterSession = f.prepare(); SequenceMltVideoGraph after;
    require(after.prepare(afterSession, cancelled, &f.error) && before.frameCount() == after.frameCount(), f.error);
    // 实际解码逐帧比对，包含重复源帧内的切点；反向读取覆盖随机定位。
    for (qint64 frame = before.frameCount() - 1; frame >= 0; --frame) {
        SequenceVideoFrame a, b;
        require(before.readFrame(frame, &a, &f.error) && after.readFrame(frame, &b, &f.error), f.error);
        require(a.rgba64 == b.rgba64, "split changed decoded frame " + QString::number(frame));
    }
    require(before.finish(&f.error) && after.finish(&f.error), f.error);
    SequencePictureSnapshot isolated;
    require(isolated.prepare(worker, afterSession, 2, after.frameCount(), f.cancelled, &f.error), f.error);
    SequenceMltVideoGraph reference;
    require(reference.prepare(beforeSession, cancelled, &f.error), f.error);
    for (qint64 frame = 2; frame < reference.frameCount(); ++frame) {
        SequenceVideoFrame a, b;
        require(reference.readFrame(frame, &a, &f.error) && isolated.readFrame(frame, f.cancelled, &b, &f.error)
            && a.rgba64 == b.rgba64, "isolated worker lost split sampling window: " + f.error);
    }
    require(reference.finish(&f.error), f.error);
    f.draft.editSequences = saved;
    std::cout << "PASS mixed-rate split pixels, repeated-frame cut phase, reverse seeks and isolated picture worker\n";
}
void assembledFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences;
    auto& sequence = f.draft.editSequences[0]; sequence.frameRate = {50, 1};
    sequence.width = 320; sequence.height = 180; sequence.audioTracks.clear();
    sequence.videoTracks = {{id(), "目标", true, {f.clip(0, 2, 3, 11)}},
        {id(), "隐藏来源", false, {f.clip(3, 0, 1, 17)}}};
    const auto original = sequence;
    const qint64 oldEnd = 2 + sequenceVideoFrameCount(original.videoTracks[0].clips[0], original.frameRate);
    auto cancelled = std::make_shared<std::atomic_bool>(false);
    SequenceMltVideoGraph before, donor;
    require(before.prepare(f.prepare(), cancelled, &f.error), f.error);
    sequence.videoTracks[0].visible = false; sequence.videoTracks[1].visible = true;
    require(donor.prepare(f.prepare(), cancelled, &f.error), f.error);
    QList<QByteArray> oldPixels, donorPixels;
    for (qint64 frame = 0; frame < oldEnd; ++frame) {
        SequenceVideoFrame picture; require(before.readFrame(frame, &picture, &f.error), f.error); oldPixels.append(picture.rgba64);
    }
    for (qint64 frame = 0; frame < donor.frameCount(); ++frame) {
        SequenceVideoFrame picture; require(donor.readFrame(frame, &picture, &f.error), f.error); donorPixels.append(picture.rgba64);
    }
    require(before.finish(&f.error) && donor.finish(&f.error), f.error);
    for (const auto* operation : {"copy", "insert", "overwrite", "replace"}) {
        SequenceAssemblyRequest request{operation, original.videoTracks[1].clips[0].id, original.videoTracks[0].id, {}, 3, 5, 5, false, {}};
        if (request.operation == "copy") request.position = oldEnd + 2;
        if (request.operation == "replace") {
            request.targetId = original.videoTracks[0].clips[0].id; request.position = 0;
            request.preserveDuration = true; request.length = oldEnd - 2;
        }
        SequenceAssemblyPlan plan; require(planSequenceAssembly(original, request, &plan, &f.error), f.error);
        sequence = plan.sequence; auto session = f.prepare(); SequenceMltVideoGraph after;
        require(after.prepare(session, cancelled, &f.error), f.error);
        const qint64 position = request.operation == "replace" ? 2 : request.position;
        const qint64 end = request.operation == "insert" ? oldEnd + request.length
            : request.operation == "copy" ? position + request.length : oldEnd;
        std::unique_ptr<SequencePictureSnapshot> isolated;
        if (request.operation == "overwrite") {
            isolated = std::make_unique<SequencePictureSnapshot>();
            require(isolated->prepare(worker, session, 0, end, f.cancelled, &f.error), f.error);
        }
        // 独立拼接原始解码帧作为参照，覆盖重复源帧内部的切点及空隙；不读取编辑后片段计算预期。
        for (qint64 frame = end - 1; frame >= 0; --frame) {
            QByteArray expected;
            if (frame >= position && frame < position + request.length) expected = donorPixels[3 + frame - position];
            else {
                const qint64 oldFrame = request.operation == "insert" && frame >= position + request.length ? frame - request.length : frame;
                expected = oldFrame < oldEnd ? oldPixels[oldFrame] : oldPixels[0];
            }
            SequenceVideoFrame actual; require(after.readFrame(frame, &actual, &f.error), f.error);
            require(actual.rgba64 == expected, "assembled pixels differ: " + request.operation + " frame=" + QString::number(frame));
            if (isolated) {
                SequenceVideoFrame remote; require(isolated->readFrame(frame, f.cancelled, &remote, &f.error) && remote.rgba64 == expected,
                    "isolated assembled pixels differ: " + f.error);
            }
        }
        require(after.finish(&f.error), f.error);
    }
    f.draft.editSequences = saved;
    std::cout << "PASS copy/insert/overwrite/replace actual mixed-rate pixels, reverse reads, untouched outside intervals and isolated worker\n";
}
void fineEditedFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences;
    auto& sequence = f.draft.editSequences[0]; sequence.frameRate = f.inputs[0].probe.frameRate;
    sequence.width = 320; sequence.height = 180; sequence.audioTracks.clear();
    sequence.videoTracks = {{id(), "原始完整来源", true, {f.clip(0, 0, 0, 18)}}};
    auto cancelled = std::make_shared<std::atomic_bool>(false); SequenceMltVideoGraph source;
    require(source.prepare(f.prepare(), cancelled, &f.error), f.error);
    QList<QByteArray> originals;
    for (int frame = 0; frame < 18; ++frame) {
        SequenceVideoFrame picture; require(source.readFrame(frame, &picture, &f.error), f.error); originals.append(picture.rgba64);
    }
    require(source.finish(&f.error), f.error);
    sequence.videoTracks = {{id(), "三个相邻镜头", true, {f.clip(0, 0, 4, 8), f.clip(0, 4, 8, 12), f.clip(0, 8, 12, 16)}}};
    const auto baseline = sequence;
    struct Scenario { QString operation, edge; qint64 delta; QList<int> frames; bool isolated; };
    // 手工列出各次操作的原始源帧，不依赖被测的窗口映射算法计算期望。
    const QList<Scenario> scenarios{
        {"roll", "out", 2, {4,5,6,7,8,9,10,11,12,13,14,15}, false},
        {"slip", {}, -3, {4,5,6,7,5,6,7,8,12,13,14,15}, true},
        {"slide", {}, 2, {4,5,6,7,8,9,8,9,10,11,14,15}, false},
        {"ripple-trim", "in", -2, {4,5,6,7,6,7,8,9,10,11,12,13,14,15}, true}
    };
    for (const auto& item : scenarios) {
        SequenceFineEditPlan plan;
        require(planSequenceFineEdit(baseline, {item.operation, baseline.videoTracks[0].clips[1].id, item.edge, item.delta, {}}, &plan, &f.error), f.error);
        sequence = plan.sequence; auto session = f.prepare(); SequenceMltVideoGraph graph;
        require(graph.prepare(session, cancelled, &f.error) && graph.frameCount() == item.frames.size(), f.error);
        std::unique_ptr<SequencePictureSnapshot> isolated;
        if (item.isolated) {
            isolated = std::make_unique<SequencePictureSnapshot>();
            require(isolated->prepare(worker, session, 0, graph.frameCount(), f.cancelled, &f.error), f.error);
        }
        for (qint64 frame = graph.frameCount() - 1; frame >= 0; --frame) {
            SequenceVideoFrame picture; require(graph.readFrame(frame, &picture, &f.error), f.error);
            require(picture.rgba64 == originals[item.frames[frame]], "fine edit read wrong actual source: " + item.operation + " frame=" + QString::number(frame));
            if (isolated) {
                SequenceVideoFrame remote;
                require(isolated->readFrame(frame, f.cancelled, &remote, &f.error) && remote.rgba64 == picture.rgba64,
                    "isolated source handle pixels differ: " + f.error);
            }
        }
        require(graph.finish(&f.error), f.error);
    }
    for (const qint64 delta : {-5, 10}) {
        sequence = baseline; sequence.frameRate = {50, 1};
        sequence.videoTracks[0].clips = {f.clip(0, 4, 5, 10)};
        SequenceFineEditPlan plan;
        require(planSequenceFineEdit(sequence, {"slip", sequence.videoTracks[0].clips[0].id, {}, delta, {}}, &plan, &f.error), f.error);
        sequence = plan.sequence; SequenceMltVideoGraph graph;
        require(graph.prepare(f.prepare(), cancelled, &f.error), f.error);
        for (qint64 local = 0; local < 11; ++local) {
            const qint64 numerator = (local + delta) * 24000, denominator = 50050;
            const int native = int(5 + (numerator < 0 ? -((-numerator + denominator - 1) / denominator) : numerator / denominator));
            SequenceVideoFrame picture;
            require(graph.readFrame(4 + local, &picture, &f.error) && picture.rgba64 == originals[native],
                "mixed-rate signed handle rounding read wrong native frame: " + f.error);
        }
        require(graph.finish(&f.error), f.error);
    }
    f.draft.editSequences = saved;
    std::cout << "PASS roll/slip/slide/ripple actual source-handle pixels, mixed-rate signed rounding, reverse reads and isolated format-13 worker\n";
}
void synchronizedFrames(Fixture& f, const QString& worker)
{
    const auto saved = f.draft.editSequences;
    auto& sequence = f.draft.editSequences[0]; sequence.frameRate = f.inputs[0].probe.frameRate;
    sequence.width = 320; sequence.height = 180; sequence.audioTracks.clear();
    sequence.videoTracks = {{id(), "完整原件", true, {f.clip(0, 0, 0, 18)}}};
    auto cancelled = std::make_shared<std::atomic_bool>(false); SequenceMltVideoGraph source;
    require(source.prepare(f.prepare(), cancelled, &f.error), f.error); QList<QByteArray> originals;
    for (int frame = 0; frame < 18; ++frame) { SequenceVideoFrame picture; require(source.readFrame(frame, &picture, &f.error), f.error); originals.append(picture.rgba64); }
    require(source.finish(&f.error), f.error);
    const auto video = f.clip(0, 4, 8, 12), anchor = f.clip(0, 4, 8, 12);
    sequence.videoTracks = {{id(), "画面", true, {video}}, {id(), "参照", false, {anchor}}};
    SequenceSyncPlan sync; SequenceFineEditPlan edit;
    require(planSequenceSynchronization(sequence, {"create", {}, "来源同步", anchor.id, {video.id, anchor.id}}, &sync, &f.error), f.error);
    require(planSequenceFineEdit(sync.sequence, {"slip", video.id, {}, 2, {}}, &edit, &f.error), f.error);
    require(planSequenceSynchronization(edit.sequence, {"resync", sync.sequence.syncGroups[0].id, {}, anchor.id, {}}, &sync, &f.error), f.error);
    sequence = sync.sequence; require(sequence.videoTracks[0].clips[0].startFrame == 6, "sync restored wrong timeline position");
    sequence.productionRecords = {{id(), sequence.episodeId, "shot", id(), "原镜头", "needs_shot", "补拍说明", QString(64, 'a'), {}}};
    auto session = f.prepare(); SequencePictureSnapshot isolated;
    require(isolated.prepare(worker, session, 6, 10, f.cancelled, &f.error), f.error);
    for (int frame = 6; frame < 10; ++frame) {
        SequenceVideoFrame picture; require(isolated.readFrame(frame, f.cancelled, &picture, &f.error), f.error);
        require(picture.rgba64 == originals[frame + 4], "format-15 production metadata changed synchronized source pixels");
    }
    require(isolated.verifySources(f.cancelled, &f.error), f.error); f.draft.editSequences = saved;
    std::cout << "PASS real source slip/resync pixels and isolated format-15 worker with production records\n";
}
void customCanvas(Fixture& f, const QString& worker)
{
    const auto original = f.draft.editSequences;
    for (const auto originalSize : {QSize(1921, 1080), QSize(1080, 1921), QSize(8192, 16), QSize(16, 8192)}) {
        auto& sequence = f.draft.editSequences[0]; sequence.width = originalSize.width(); sequence.height = originalSize.height();
        sequence.videoTracks = {{id(), "自定义画幅", true, {f.clip(0, 0, 2, 5)}}}; sequence.audioTracks.clear();
        const QSize extent = originalSize == QSize(1921, 1080) ? QSize(320, 180)
            : originalSize == QSize(1080, 1921) ? QSize(180, 320)
            : originalSize == QSize(8192, 16) ? QSize(320, 1) : QSize(1, 320);
        // 已知 16:9 来源在各原画幅中的适配区域，独立列出整数像素边界。
        const QRect content = originalSize == QSize(1921, 1080) ? QRect(0, 0, 320, 180)
            : originalSize == QSize(1080, 1921) ? QRect(0, 109, 180, 101)
            : originalSize == QSize(8192, 16) ? QRect(159, 0, 1, 1) : QRect(0, 159, 1, 1);
        auto session = f.prepare(); SequencePictureSnapshot preview;
        require(preview.prepare(worker, session, 0, 2, f.cancelled, &f.error, 180000, maximumSequencePictureBytes, extent), f.error);
        SequenceVideoFrame frame; require(preview.readFrame(1, f.cancelled, &frame, &f.error), f.error);
        require(frame.width == extent.width() && frame.height == extent.height() && frame.rgba64.size() == extent.width() * extent.height() * 8,
            "custom canvas output extent wrong");
        bool colored = false;
        for (qsizetype p = 0; p < frame.rgba64.size(); p += 8) {
            colored = colored || qFromLittleEndian<quint16>(frame.rgba64.constData() + p) > 100;
            require(qFromLittleEndian<quint16>(frame.rgba64.constData() + p + 6) == 65535, "custom canvas lost alpha");
            const bool inside = content.contains(int(p / 8 % frame.width), int(p / 8 / frame.width));
            const auto red = qFromLittleEndian<quint16>(frame.rgba64.constData() + p);
            const auto green = qFromLittleEndian<quint16>(frame.rgba64.constData() + p + 2);
            const auto blue = qFromLittleEndian<quint16>(frame.rgba64.constData() + p + 4);
            require(inside ? red > 100 && green > 100 && blue > 100 : red == 0 && green == 0 && blue == 0,
                "custom canvas content/letterbox bounds wrong");
        }
        require(colored && preview.verifySources(f.cancelled, &f.error) && session->plan()->sequence.width == originalSize.width(),
            "custom canvas changed source geometry or returned black");
    }
    f.draft.editSequences = original;
    std::cout << "PASS actual worker coprime portrait/landscape and one-pixel short-edge preview, preserved original version\n";
}
void failures(Fixture& f)
{
    auto session = f.prepare(); SequenceRenderSnapshot snapshot;
    require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
    for (const QString field : {"colorTransfer", "chromaLocation", "aspectNumerator", "displayMatrix", "interlaced"}) {
        auto changed = snapshot; auto& p = changed.sources[0].probe;
        auto video = p.attributes["video"].toObject();
        if (field == "aspectNumerator") video[field] = 0;
        else if (field == "displayMatrix") { video[field] = QJsonArray{0}; video["displayMatrixPresent"] = true; }
        else if (field == "interlaced") video[field] = true;
        else video[field] = "unknown";
        p.attributes["video"] = video;
        p.revisionId = decodedProbeRevision(p);
        for (auto& track : changed.sequence.videoTracks) for (auto& clip : track.clips) if (clip.source.assetId == changed.sources[0].assetId) clip.source.probeRevisionId = p.revisionId;
        SequenceMltVideoGraph rejected; require(!rejected.prepare(changed, std::make_shared<std::atomic_bool>(false), &f.error) && rejected.frameCount() == 0, "unknown video semantics accepted: " + field);
    }
    auto cancelled = std::make_shared<std::atomic_bool>(true); SequenceMltVideoGraph graph;
    require(!graph.prepare(session, cancelled, &f.error), "pre-cancel accepted"); *cancelled = false;
    require(graph.prepare(session, cancelled, &f.error), f.error); SequenceVideoFrame unchanged; unchanged.position = -77;
    require(!graph.readFrame(18, &unchanged, &f.error) && unchanged.position == -77, "invalid frame replaced result");
    require(graph.readFrame(2, &unchanged, &f.error), f.error); *cancelled = true;
    require(!graph.readFrame(3, &unchanged, &f.error), "cancel ignored"); *cancelled = false;
    require(!graph.readFrame(3, &unchanged, &f.error) && !graph.finish(&f.error), "failed graph silently resumed");
    SequenceMltVideoGraph tampered; require(tampered.prepare(session, cancelled, &f.error), f.error);
    require(tampered.readFrame(6, &unchanged, &f.error), f.error);
    const auto path = QDir(f.project.path).filePath(f.inputs[0].asset.relativePath); const auto saved = read(path); auto changed = saved; changed[100] ^= 1; write(path, changed);
    require(!tampered.finish(&f.error), "changed project original did not invalidate finish"); write(path, saved);
    SequenceMltVideoGraph retry; require(retry.prepare(session, cancelled, &f.error) && retry.readFrame(17, &unchanged, &f.error) && retry.finish(&f.error), f.error);
    std::cout << "PASS unknown color/chroma/aspect/rotation/scan rejection, bounds, cancellation latching, changed original and independent retry\n";
}
void commonClock(Fixture& f)
{
    const auto path = f.root.filePath("tail.wav"); require(writeSilentWave(path, 1200), "write audio tail");
    MediaAssetDraft asset; require(storeShotMediaAsset(f.project.path, path, "audio", &asset, &f.error), f.error);
    DecodedStreamProbe probe;
    require(probeMediaInWorker(f.worker, {QDir(f.project.path).filePath(asset.relativePath), asset.sha256, asset.fileSize, 0},
        f.cancelled, &probe, &f.error), f.error);
    f.draft.mediaAssets.append(asset);
    SequenceAudioClip clip; clip.id = id(); clip.source = {asset.id, asset.sha256, probe.revisionId, 0};
    clip.sourceSampleRate = probe.sampleRate; clip.sourceSampleCount = probe.sampleCount;
    clip.sourceIn = 7; clip.sourceOut = probe.sampleCount - 9; clip.startSample = 123;
    auto& sequence = f.draft.editSequences[0]; sequence.audioTracks = {{id(), "跨镜头声音", false, {clip}}};
    const FrameTime clock(sequence.frameRate);
    const qint64 expectedSamples = 123 + (probe.sampleCount - 16) * 3;
    const qint64 expectedFrames = clock.frameAtSample(expectedSamples - 1, 48000) + 1;
    for (bool audioOnly : {false, true}) {
        if (audioOnly) sequence.videoTracks.clear();
        auto session = f.prepare(); auto cancelled = std::make_shared<std::atomic_bool>(false);
        SequenceMltAudioGraph audio; SequenceMltVideoGraph video;
        require(audio.prepare(session, cancelled, &f.error) && video.prepare(session, cancelled, &f.error), f.error);
        require(audio.frameCount() == expectedFrames && video.frameCount() == expectedFrames
            && audio.contentSamples() == expectedSamples && expectedFrames > 18, "audio/video tail or frame count diverged");
        for (qint64 position : {qint64(0), qint64(17), qint64(18), expectedFrames - 1, qint64(6)}) {
            SequenceVideoFrame picture; SequenceAudioBlock sound;
            require(video.readFrame(position, &picture, &f.error) && audio.readFrame(position, &sound, &f.error), f.error);
            require(picture.position == position && sound.firstSample == clock.sampleAt(position, 48000)
                && sound.sampleCount == clock.sampleAt(position + 1, 48000) - sound.firstSample,
                "actual picture and audio sample intervals diverged");
            require(sound.pcm == QByteArray(sound.sampleCount * 8, '\0'), "silent reference or last-frame padding changed");
            if (audioOnly || position >= 18) {
                for (qsizetype offset = 0; offset < picture.rgba64.size(); offset += 8)
                    require(picture.rgba64.mid(offset, 6) == QByteArray(6, '\0')
                        && qFromLittleEndian<quint16>(picture.rgba64.constData() + offset + 6) == 65535,
                        "audio tail repeated a picture instead of an opaque black frame");
            }
        }
        require(audio.finish(&f.error) && video.finish(&f.error), f.error);
    }
    std::cout << "PASS actual common audio/video clock, non-aligned sample tail, end padding and audio-only black sequence\n";
}
void mkvPersistence(Fixture& f)
{
    ProjectRepository repository; ProjectInfo info; ProjectDraft draft;
    require(repository.setLibraryRoot(f.root.filePath("保存库"), &f.error)
        && repository.createProject("MKV 原件往返", {}, "single_short", &info, &f.error)
        && repository.loadDraft(&draft, &f.error), f.error);
    MediaAssetDraft asset;
    const auto source = QDir(f.project.path).filePath(f.inputs[0].asset.relativePath);
    const auto original = read(source);
    require(storeShotMediaAsset(info.path, source, "video", &asset, &f.error), f.error);
    require(asset.format == "mkv" && asset.sha256 == f.inputs[0].asset.sha256, "MKV identity changed on import");
    draft.mediaAssets.append(asset);
    auto sequence = f.draft.editSequences[0]; sequence.episodeId = draft.episodes[0].id;
    sequence.audioTracks.clear(); auto clip = f.clip(0, 0, 2, 8); clip.source.assetId = asset.id;
    sequence.videoTracks = {{id(), "实际 MKV", true, {clip}}}; draft.editSequences = {sequence};
    require(repository.saveDraft(draft, &f.error), f.error); repository.closeProject();
    require(repository.openProject(info.path, &info, &f.error) && repository.loadDraft(&draft, &f.error)
        && draft.editSequences == QList<EditSequenceDraft>{sequence}, f.error);
    repository.closeProject();
    const auto package = f.root.filePath("actual-mkv.sfpackage");
    require(ProjectPackageService::createPackage(info, package, ProjectPackageContents{}, &f.error), f.error);
    const auto restoredRoot = f.root.filePath("恢复库"); require(QDir().mkpath(restoredRoot), "restore root");
    ProjectInfo restored;
    require(ProjectPackageService::restorePackage(package, restoredRoot, &restored, &f.error)
        && repository.setLibraryRoot(restoredRoot, &f.error) && repository.openProject(restored.path, &restored, &f.error)
        && repository.loadDraft(&draft, &f.error), f.error);
    require(draft.mediaAssets.size() == 1 && draft.mediaAssets[0].format == "mkv"
        && read(QDir(restored.path).filePath(draft.mediaAssets[0].relativePath)) == original
        && draft.editSequences == QList<EditSequenceDraft>{sequence}, "MKV package changed actual source or edit identity");
    std::cout << "PASS actual FFV1/MKV import, save/reopen and package restore preserving bytes and sequence identity\n";
}
void pictureWorker(Fixture& f, const QString& worker)
{
    auto session = f.prepare(); QString path;
    {
        SequencePictureSnapshot preview;
        require(preview.prepare(worker, session, 2, 18, f.cancelled, &f.error), f.error);
        path = preview.path();
        require(preview.receipt().firstFrame == 2 && preview.receipt().frameCount == 16
            && preview.verifySources(f.cancelled, &f.error) && preview.matchesContext(f.project, f.draft), f.error);
        auto edited = f.draft; edited.editSequences[0].videoTracks[0].visible = false;
        require(!preview.matchesContext(f.project, edited), "stale sequence accepted worker pictures");
        SequenceMltVideoGraph graph; auto cancelled = std::make_shared<std::atomic_bool>(false);
        require(graph.prepare(session, cancelled, &f.error), f.error);
        for (qint64 position : {17, 2, 7, 4, 14, 10, 11, 17}) {
            SequenceVideoFrame received, expected;
            require(preview.readFrame(position, f.cancelled, &received, &f.error) && graph.readFrame(position, &expected, &f.error), f.error);
            require(received.position == position && received.width == expected.width && received.height == expected.height
                && received.rgba64 == expected.rgba64, "worker frame differs from independently tested graph");
        }
        require(graph.finish(&f.error), f.error);
        const auto saved = read(path);
        require(!preview.prepare(worker, session, 2, 3, f.cancelled, &f.error) && read(path) == saved, "completed frame cache overwritten");
        SequenceVideoFrame unchanged; unchanged.position = -77;
        require(!preview.readFrame(1, f.cancelled, &unchanged, &f.error) && unchanged.position == -77, "out-of-range picture replaced output");
        auto changed = saved; changed[0] ^= 1; write(path, changed);
        require(!preview.readFrame(2, f.cancelled, &unchanged, &f.error) && unchanged.position == -77
            && !preview.verifySources(f.cancelled, &f.error), "same-size frame cache change accepted"); write(path, saved);
        f.cancelled = true;
        require(!preview.readFrame(2, f.cancelled, &unchanged, &f.error) && unchanged.position == -77, "cancelled frame read succeeded"); f.cancelled = false;
    }
    require(!QFileInfo::exists(path), "picture cache leaked after owner release");
    {
        const auto& sequence = session->plan()->sequence;
        const QSize extent(sequence.width / 2, sequence.height / 2);
        SequencePictureSnapshot preview; SequenceRenderSnapshot snapshot;
        require(makeSequenceRenderSnapshot(*session, &snapshot, &f.error), f.error);
        require(preview.prepare(worker, session, 2, 6, f.cancelled, &f.error, 180000, maximumSequencePictureBytes, extent), f.error);
        SequenceMltVideoGraph graph; auto cancelled = std::make_shared<std::atomic_bool>(false);
        require(graph.prepare(snapshot, cancelled, &f.error, extent), f.error);
        for (qint64 position : {2, 5, 3}) {
            SequenceVideoFrame received, expected;
            require(preview.readFrame(position, f.cancelled, &received, &f.error) && graph.readFrame(position, &expected, &f.error), f.error);
            require(received.width == extent.width() && received.height == extent.height() && received.rgba64 == expected.rgba64,
                "scaled worker frame differs or lost requested extent");
        }
        require(graph.finish(&f.error) && preview.matchesContext(f.project, f.draft)
            && snapshot.sequence.width == sequence.width && snapshot.sequence.height == sequence.height, "display size changed source identity");
    }
    std::cout << "PASS isolated picture worker: exact frame bytes/identity, random access, context, changed output rejection and cleanup\n";
}
void pictureFailures(Fixture& f, const QString& worker, const QString& stub)
{
    auto session = f.prepare(); SequencePictureRequest request;
    require(makeSequenceRenderSnapshot(*session, &request.snapshot, &f.error), f.error);
    request.firstFrame = 2; request.endFrame = 5; QByteArray bytes;
    require(encodeSequencePictureRequest(request, &bytes, &f.error), f.error);
    auto json = QJsonDocument::fromJson(bytes).object();
    for (const auto* key : {"firstFrame", "endFrame", "maximumBytes", "formatVersion", "snapshot", "displayWidth", "displayHeight"}) {
        auto changed = json; changed.remove(key); SequencePictureRequest output; output.firstFrame = -77;
        require(!decodeSequencePictureRequest(QJsonDocument(changed).toJson(), &output, &f.error) && output.firstFrame == -77, "missing request field accepted");
    }
    for (const auto& value : {QJsonValue(.5), QJsonValue("2"), QJsonValue(-1)}) {
        auto changed = json; changed["firstFrame"] = value; SequencePictureRequest output; output.firstFrame = -77;
        require(!decodeSequencePictureRequest(QJsonDocument(changed).toJson(), &output, &f.error) && output.firstFrame == -77, "bad frame coordinate accepted");
    }
    auto excessive = request; excessive.endFrame = excessive.firstFrame + 129;
    require(!encodeSequencePictureRequest(excessive, &bytes, &f.error), "unbounded frame batch accepted");
    excessive = request; excessive.maximumBytes = 1;
    require(!encodeSequencePictureRequest(excessive, &bytes, &f.error), "picture output budget ignored");
    for (const auto& size : {QSize(0, 0), QSize(8, 8), QSize(request.snapshot.sequence.width + 1, request.snapshot.sequence.height), QSize(160, 160)}) {
        excessive = request; excessive.displaySize = size;
        require(!encodeSequencePictureRequest(excessive, &bytes, &f.error), "invalid or distorted display extent accepted");
    }
    platform::MediaTemporaryDirectory directory("sequence-picture"); require(directory.isValid(), "picture task directory");
    write(directory.filePath("request.json"), bytes); // 编码失败应保留最后的有效请求。
    QJsonObject response{{"sentinel", 1}};
    const auto environment = isolatedMediaWorkerEnvironment(worker);
    for (const auto* name : {"frames.rgba64", "frames.rgba64.part"}) {
        const auto path = directory.filePath(name); write(path, "old-file");
        require(!runMediaWorker(worker, directory.filePath("request.json"), {}, 15000, f.cancelled, &response, &f.error, &environment)
            && response == QJsonObject{{"sentinel", 1}} && read(path) == "old-file", "old picture target/staging overwritten");
        require(QFile::remove(path), "remove fixture old file");
    }
    const auto original = request.snapshot.sources[0].originalPath; const auto saved = read(original);
    auto changed = saved; changed[100] ^= 1; write(original, changed);
    require(!runMediaWorker(worker, directory.filePath("request.json"), {}, 15000, f.cancelled, &response, &f.error, &environment)
        && !QFileInfo::exists(directory.filePath("frames.rgba64")), "worker accepted changed source"); write(original, saved);
    const auto bundle = f.root.filePath("画面组件 独立包"); require(QDir().mkpath(bundle), "worker bundle directory");
    const QDir source(QFileInfo(worker).absolutePath()); QDirIterator it(source.path(), QDir::Files, QDirIterator::Subdirectories);
    while (it.hasNext()) {
        it.next(); const auto destination = QDir(bundle).filePath(source.relativeFilePath(it.filePath()));
        require(QDir().mkpath(QFileInfo(destination).absolutePath()) && QFile::copy(it.filePath(), destination), "copy picture dependency");
    }
    const auto isolated = QDir(bundle).filePath("SceneForgePictureWorker.exe"); SequencePictureSnapshot preview;
    for (const auto* name : {"modules/libmltavformat.dll", "avfilter-11.dll", "swresample-6.dll"}) {
        const auto dependency = QDir(bundle).filePath(name); require(QFile::rename(dependency, dependency + ".away"), "hide dependency");
        require(!preview.prepare(isolated, session, 2, 5, f.cancelled, &f.error) && preview.path().isEmpty(), "missing video dependency accepted");
        require(QFile::rename(dependency + ".away", dependency), "restore dependency");
    }
    for (const auto* mode : {"invalid", "oversized", "wrong-context", "wrong-sha", "wrong-frame-sha", "wrong-range", "wrong-color", "fractional", "truncated", "source-changed", "timeout"}) {
        const auto fake = QDir(bundle).filePath(QString::fromLatin1(mode) + ".exe"); require(QFile::copy(stub, fake), "copy picture fault helper");
        require(!preview.prepare(fake, session, 2, 5, f.cancelled, &f.error, mode == QString("timeout") ? 1000 : 15000)
            && preview.path().isEmpty() && !f.error.isEmpty(), "picture fault accepted: " + QString::fromLatin1(mode));
        if (mode == QString("source-changed")) { require(read(original) != saved, "fault helper did not change actual source"); write(original, saved); }
    }
    f.cancelled = true;
    require(!preview.prepare(isolated, session, 2, 5, f.cancelled, &f.error), "pre-cancelled picture preparation succeeded"); f.cancelled = false;
    require(preview.prepare(isolated, session, 2, 5, f.cancelled, &f.error), f.error);
    // 在实际渲染回调中模拟目标抢占、取消和来源变化；都不得发布不完整结果。
    auto cancel = std::make_shared<std::atomic_bool>(false);
    for (int mode = 0; mode < 3; ++mode) {
        platform::MediaTemporaryDirectory target("sequence-picture"); SequencePictureReceipt receipt; receipt.firstFrame = -77;
        const auto output = target.filePath("frames.rgba64");
        require(!writeSequencePicturePreview(request, output, cancel, &receipt, &f.error, [&](qint64 done, qint64) {
            if (done != 1) return;
            if (mode == 0) write(output, "arrived-during-render");
            if (mode == 1) *cancel = true;
            if (mode == 2) write(original, changed);
        }) && receipt.firstFrame == -77 && !QFileInfo::exists(output + ".part"), "interrupted render published partial output");
        if (mode == 0) require(read(output) == "arrived-during-render", "concurrent target deleted");
        else require(!QFileInfo::exists(output), "failed picture file published");
        *cancel = false; write(original, saved);
    }
    std::cout << "PASS picture request budgets, old/concurrent target preservation, missing runtime, 11 protocol faults, changed source, cancellation and retry\n";
}
void pictureCancellation(Fixture& f, const QString& worker)
{
    auto session = f.prepare(); QString runningDirectory;
    const auto baseline = QDir(platform::mediaTemporaryRoot()).entryList({"job-*"}, QDir::Dirs | QDir::NoDotAndDotDot);
    std::jthread observer([&](std::stop_token stop) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(15);
        while (!stop.stop_requested() && std::chrono::steady_clock::now() < deadline) {
            const QDir root(platform::mediaTemporaryRoot());
            for (const auto& name : root.entryList({"job-*"}, QDir::Dirs | QDir::NoDotAndDotDot)) {
                if (baseline.contains(name)) continue;
                const auto path = root.filePath(name);
                if (QFileInfo(QDir(path).filePath("frames.rgba64.part")).size() > 0) { runningDirectory = path; f.cancelled = true; return; }
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(2));
        }
    });
    SequencePictureSnapshot preview;
    const bool success = preview.prepare(worker, session, 0, 18, f.cancelled, &f.error, 20000);
    observer.request_stop(); observer.join();
    require(!runningDirectory.isEmpty() && f.cancelled && !success && preview.path().isEmpty()
        && !QFileInfo::exists(runningDirectory), "in-flight picture cancellation did not discard actual partial output");
    f.cancelled = false;
    require(preview.prepare(worker, session, 4, 5, f.cancelled, &f.error), f.error);
    std::cout << "PASS actual picture worker cancellation after nonempty staging, process termination, cleanup and retry\n";
}
void actualRejectedSources(const QString& worker, const QString& ffmpeg)
{
    Fixture f(worker, ffmpeg); const FrameRate requested{60000, 1001};
    f.input("sdr", 32, 32, false, requested, false);
    require(f.inputs[0].probe.frameRate != requested, "pinned MKV fractional-rate behavior changed; review fixture");
    EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id();
    sequence.episodeId = f.draft.episodes[0].id; sequence.name = "实际帧率不符"; sequence.language = "中文";
    sequence.width = 32; sequence.height = 32; sequence.frameRate = requested;
    auto clip = f.clip(0, 0, 0, 18); clip.sourceRate = requested;
    sequence.videoTracks = {{id(), "画面", true, {clip}}}; f.draft.editSequences = {sequence};
    SequenceMediaSession rejected;
    require(!rejected.prepare(f.project, f.draft, sequence.versionId, worker, f.cancelled, &f.error)
        && !rejected.isPrepared() && !f.error.isEmpty(), "actual fractional rate was silently rounded to requested rate");
    const auto path = f.root.filePath("unknown-color.mp4");
    command(ffmpeg, {"-f", "lavfi", "-i", "testsrc2=s=32x32:r=25", "-frames:v", "3", "-c:v", "mpeg4", "-an", path});
    MediaAssetDraft asset; require(storeShotMediaAsset(f.project.path, path, "video", &asset, &f.error), f.error);
    DecodedStreamProbe probe;
    require(probeMediaInWorker(worker, {QDir(f.project.path).filePath(asset.relativePath), asset.sha256, asset.fileSize, 0}, f.cancelled, &probe, &f.error), f.error);
    SequenceDisplayInput unchanged; unchanged.width = -77;
    require(!sequenceVideoDisplayInput(probe, &unchanged, &f.error) && unchanged.width == -77, "actual untagged color was silently guessed");
    std::cout << "PASS actual MKV rate mismatch and actual untagged MP4 color rejection without guessing\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        require(app.arguments().size() == 5, "probe worker, ffmpeg, picture worker and fault helper paths required");
        require(mlt_factory_init(std::getenv("MLT_REPOSITORY")) != nullptr, "MLT init");
        struct Close { ~Close() { mlt_factory_close(); } } close;
        actualRejectedSources(app.arguments()[1], app.arguments()[2]);
        for (const auto rate : {FrameRate{24000, 1001}, FrameRate{30000, 1001}, FrameRate{60000, 1001}}) {
            Fixture fixture(app.arguments()[1], app.arguments()[2]);
            // 当前 Matroska 写入/探测对 60000/1001 返回另一个有理数；不静默取整。
            // 精确 59.94 用 MP4 覆盖，其余两组同时验证十位 SDR/PQ/HLG。
            const bool mp4Only = rate.numerator == 60000;
            for (int i = 0; i < 5; ++i) fixture.input(mp4Only ? "sdr" : i == 1 ? "pq" : i == 2 ? "hlg" : "sdr",
                i == 0 ? 320 : i == 1 ? 160 : i == 2 ? 128 : 96, i == 0 ? 180 : i == 1 ? 120 : i == 2 ? 96 : 64, mp4Only || i >= 3, rate);
            fixture.sequence(); render(fixture);
            convertedFrames(fixture); splitFrames(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) effectsFrames(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) gradedFrames(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) maskedFrames(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) chromaKeyFrames(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) filteredFrames(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) retimedFrames(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) { customCanvas(fixture, app.arguments()[3]); assembledFrames(fixture, app.arguments()[3]); fineEditedFrames(fixture, app.arguments()[3]); synchronizedFrames(fixture, app.arguments()[3]); }
            fixture.draft.editSequences[0].width = 180; fixture.draft.editSequences[0].height = 320;
            render(fixture); failures(fixture);
            pictureWorker(fixture, app.arguments()[3]);
            if (rate.numerator == 24000) { pictureFailures(fixture, app.arguments()[3], app.arguments()[4]); pictureCancellation(fixture, app.arguments()[3]); }
            if (!mp4Only) mkvPersistence(fixture);
            commonClock(fixture);
        }
        return 0;
    } catch (const std::exception& exception) { std::cerr << exception.what() << '\n'; return 1; }
}
