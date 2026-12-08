#include "../src/project/sequencevideoeffectplan.h"
#include "../src/project/sequencevideoeffectcodec.h"
#include "../src/project/sequencecut.h"
#include "../src/project/editsequencecodec.h"
#include "../src/project/editsequencediff.h"
#include "../src/project/editsequenceformat.h"
#include "../src/media/sequenceeffectrender.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
SequenceVideoEffect effect(const QString& kind) { return defaultSequenceVideoEffect(kind, 100, id()); }
#ifndef SCENEFORGE_EFFECT_PIXELS_ONLY
EditSequenceDraft sequence()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "效果样例"; s.language = "中文"; s.frameRate = {25, 1}; s.width = 320; s.height = 180;
    SequenceVideoClip c; c.id = id(); c.source = {id(), QString(64, 'a'), id(), 0}; c.sourceRate = {25, 1};
    c.sourceFrameCount = 100; c.sourceIn = 10; c.sourceOut = 90; c.startFrame = 5;
    s.videoTracks = {{id(), "画面", true, {c}}}; return s;
}
void curveAndStructure()
{
    auto e = effect("transform"); QString error;
    e.parameters["x"] = {.9, {{10, 0, "linear"}, {50, 1, "smooth"}, {90, 0, "hold"}}};
    require(validateSequenceVideoEffects({e}, 100, &error), error);
    const auto& curve = e.parameters["x"];
    require(sequenceEffectValue(curve, 0) == 0 && sequenceEffectValue(curve, 30) == .5
        && sequenceEffectValue(curve, 60) == .84375 && sequenceEffectValue(curve, 99) == 0, "independent interpolation values");
    auto hold = curve; hold.keys[0].interpolation = "hold";
    require(sequenceEffectValue(hold, 49) == 0 && sequenceEffectValue(hold, 50) == 1, "hold boundary");
    require(sequenceEffectValue({.125, {}}, 60) == .125, "constant curve");
    for (int invalid = 0; invalid < 8; ++invalid) {
        auto bad = e;
        if (invalid == 0) bad.parameters["x"].keys[1].frame = 10;
        if (invalid == 1) bad.parameters["x"].keys[1].value = std::numeric_limits<double>::infinity();
        if (invalid == 2) bad.parameters["x"].keys[0].frame = -1;
        if (invalid == 3) bad.endFrame = 90;
        if (invalid == 4) bad.parameters["unknown"] = {};
        if (invalid == 5) bad.parameters["x"].keys[0].interpolation = "expression";
        if (invalid == 6) bad.mode = "guess";
        if (invalid == 7) bad.enabled = false, bad.endFrame = 101;
        require(!validateSequenceVideoEffects({bad}, 100, &error), "invalid effect accepted " + QString::number(invalid));
    }
    require(!validateSequenceVideoEffects({e, e}, 100, &error), "duplicate effect accepted");
    auto s = sequence(); const auto original = s;
    require(planSequenceVideoEffects(s, s.videoTracks[0].clips[0].id, {e}, &s, &error), error);
    QByteArray bytes; require(encodeEditSequence(s, &bytes, &error), error);
    require(QJsonDocument::fromJson(bytes).object()["formatVersion"] == 17, "new format not selected");
    auto decoded = original; require(decodeEditSequence(bytes, &decoded, &error) && decoded == s, error);
    auto malformed = QJsonDocument::fromJson(bytes).object(); malformed["formatVersion"] = 16;
    require(!decodeEditSequence(QJsonDocument(malformed).toJson(), &decoded, &error) && decoded == s, "legacy format swallowed effects");
    require(encodeEditSequence(original, &bytes, &error) && QJsonDocument::fromJson(bytes).object()["formatVersion"] == 2, "legacy default changed");
    SequenceCutPlan cut;
    require(planSequenceCut(s, {"split", s.videoTracks[0].clips[0].id, {}, 35}, &cut, &error), error);
    const auto& left = cut.sequence.videoTracks[0].clips[0]; const auto& right = cut.sequence.videoTracks[0].clips[1];
    require(left.effects == right.effects && left.effects == s.videoTracks[0].clips[0].effects, "split animation changed");
    for (qint64 frame = 5; frame < 85; ++frame) {
        const auto& part = frame < 35 ? left : right;
        const auto a = sequenceVideoSourcePosition(s.videoTracks[0].clips[0], s.frameRate, frame - 5);
        const auto b = sequenceVideoSourcePosition(part, s.frameRate, frame - part.startFrame);
        require(a == b && sequenceEffectValue(part.effects[0].parameters["x"], b) == sequenceEffectValue(curve, a), "split keyframe/source drift");
    }
    const auto saved = s; s.lockedIds = {s.videoTracks[0].id}; auto sentinel = original;
    require(!planSequenceVideoEffects(s, s.videoTracks[0].clips[0].id, {}, &sentinel, &error) && sentinel == original, "locked effects mutated output");
    s = saved; require(forkEditSequenceVersion(s, "独立版本", &decoded, &error), error);
    decoded.videoTracks[0].clips[0].effects[0].enabled = false;
    require(s.videoTracks[0].clips[0].effects[0].enabled && !compareSequenceContents(s, decoded).isEmpty(), "fork/difference effects lost");
    EditSequenceDraft converted; QStringList notices;
    require(planSequenceFormat(s, {320, 180, 2, {50, 1}}, &converted, &notices, &error), error);
    const auto& mapped = converted.videoTracks[0].clips[0];
    require(mapped.effects == s.videoTracks[0].clips[0].effects, "frame-rate change rewrote source keyframes");
    for (qint64 offset = 0; offset < sequenceVideoFrameCount(mapped, converted.frameRate); offset += 2) {
        const auto position = sequenceVideoSourcePosition(mapped, converted.frameRate, offset);
        require(sequenceEffectValue(mapped.effects[0].parameters["x"], position) == sequenceEffectValue(curve, position), "frame-rate change lost source animation");
    }
    std::cout << "PASS strict curves, independent interpolation, format isolation, split animation, locks and independent versions\n";
}
#endif
QImage pattern()
{
    QImage image(32, 16, QImage::Format_RGBA64); image.fill(Qt::black);
    for (int y = 0; y < 16; ++y) {
        auto* row = reinterpret_cast<QRgba64*>(image.scanLine(y));
        for (int x = 0; x < 32; ++x) row[x] = QRgba64::fromRgba64(quint16(x * 1500), quint16(y * 3000), 12345, 65535);
    }
    return image;
}
void actualEffects()
{
    const auto image = pattern(); const auto original = image.copy(); QString error; media::SequenceEffectLayer layer;
    const auto render = [&](const QList<SequenceVideoEffect>& effects, int frame = 30, QRect content = QRect(0, 0, 32, 16)) {
        require(media::renderSequenceVideoEffects(image, image.size(), content, frame, effects, &layer, &error), error);
    };
    auto transform = effect("transform"); render({transform}); require(layer.image == image, "identity transform changed pixels");
    transform.parameters["scaleX"].value = -1; render({transform});
    for (int y = 0; y < image.height(); ++y) for (int x = 0; x < image.width(); ++x)
        require(layer.image.pixelColor(x, y).rgba64() == image.pixelColor(31 - x, y).rgba64(),
            QString("horizontal flip x=%1 y=%2 actual=%3,%4,%5,%6 expected=%7,%8,%9,%10").arg(x).arg(y)
                .arg(layer.image.pixelColor(x, y).rgba64().red()).arg(layer.image.pixelColor(x, y).rgba64().green())
                .arg(layer.image.pixelColor(x, y).rgba64().blue()).arg(layer.image.pixelColor(x, y).rgba64().alpha())
                .arg(image.pixelColor(31 - x, y).rgba64().red()).arg(image.pixelColor(31 - x, y).rgba64().green())
                .arg(image.pixelColor(31 - x, y).rgba64().blue()).arg(image.pixelColor(31 - x, y).rgba64().alpha()));
    transform.parameters["scaleY"].value = -1; render({transform});
    require(layer.image.pixelColor(3, 4) == image.pixelColor(28, 11), "vertical flip wrong");
    transform.parameters["scaleX"].value = transform.parameters["scaleY"].value = 1;
    transform.parameters["rotation"].value = 180; render({transform});
    require(layer.image.pixelColor(3, 4) == image.pixelColor(28, 11), "rotation wrong");
    transform.parameters["rotation"].value = 0;
    transform.parameters["x"].keys = {{10, 0, "linear"}, {50, .5, "linear"}};
    render({transform}, 30);
    require(layer.image.pixelColor(7, 8).alpha() == 0 && layer.image.pixelColor(20, 8) == image.pixelColor(12, 8), "actual middle keyframe not interpolated");
    auto crop = effect("crop"); crop.parameters["left"].value = .5;
    render({crop, transform}); const auto first = layer.image.copy(); render({transform, crop});
    require(first.pixelColor(20, 8).alpha() == 0 && layer.image.pixelColor(20, 8).alpha() == 255, "effect order ignored");
    auto composite = effect("composite"); composite.parameters["opacity"].keys = {{10, 0, "linear"}, {50, 1, "linear"}};
    render({composite});
    require(layer.image.pixelColor(10, 8).rgba64().alpha() == 32768, "opacity middle-frame alpha wrong");
    QImage base(image.size(), QImage::Format_RGBA64); base.fill(QColor::fromRgbF(.2, .4, .8)); const auto oldBase = base.copy();
    require(media::compositeSequenceEffectLayer(&base, layer, &error), error);
    const auto pixel = base.pixelColor(10, 8).rgba64(); const auto foreground = image.pixelColor(10, 8).rgba64(); const auto background = oldBase.pixelColor(10, 8).rgba64();
    require(std::abs(int(pixel.red()) - (int(foreground.red()) + background.red()) / 2) <= 2 && pixel.alpha() == 65535, "independent alpha composition wrong");
    composite.parameters["opacity"] = {1, {}};
    for (const auto* mode : {"multiply", "screen"}) {
        composite.mode = QString::fromLatin1(mode); render({composite}); base = oldBase;
        require(media::compositeSequenceEffectLayer(&base, layer, &error), error);
        const double a = foreground.red() / 65535.0, b = background.red() / 65535.0;
        const auto expected = std::lround((composite.mode == "multiply" ? a * b : 1 - (1 - a) * (1 - b)) * 65535);
        require(std::abs(int(base.pixelColor(10, 8).rgba64().red()) - expected) <= 2, "independent blend formula wrong");
    }
    transform.enabled = false; render({transform}, 30, QRect(4, 0, 24, 16)); require(layer.image == image, "disabled effects failed to restore original");
    transform.enabled = true; transform.parameters["x"].keys.clear(); transform.firstFrame = 20; transform.endFrame = 40;
    render({transform}, 40); require(layer.image == image, "half-open effect range wrong");
    render({transform}, 20, QRect(4, 0, 24, 16)); require(layer.image.pixelColor(2, 8).alpha() == 0 && layer.image.pixelColor(10, 8) == image.pixelColor(10, 8), "letterbox mask damaged source");
    transform.parameters["scaleX"].value = 0; render({transform}, 20);
    require(layer.image.pixelColor(16, 8).alpha() == 0, "zero scale did not reveal lower layer");
    crop.parameters["left"].value = 1; render({crop}); require(layer.image.pixelColor(16, 8).alpha() == 0, "empty crop did not reveal lower layer");
    transform = effect("transform"); transform.mode = "stretch";
    render({transform}, 30, QRect(4, 0, 24, 16)); require(layer.image.pixelColor(1, 8).alpha() > 250, "stretch failed to fill aspect padding");
    transform.mode = "cover"; render({transform}, 30, QRect(4, 0, 24, 16));
    require(layer.image.pixelColor(1, 8).alpha() > 250, "cover failed to fill aspect padding");
    require(image == original, "original image modified");
    std::cout << "PASS actual 16-bit flips/rotation, middle frames, ordered crop, alpha and independent blend math, range/disabled/source protection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
#ifndef SCENEFORGE_EFFECT_PIXELS_ONLY
        curveAndStructure();
#endif
        actualEffects(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
