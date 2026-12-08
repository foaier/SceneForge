#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideoeffectplan.h"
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

using namespace sceneforge::project;
using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
QRgba64 pixel(const QImage& image, int x, int y) { return reinterpret_cast<const QRgba64*>(image.constScanLine(y))[x]; }
void run()
{
    EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id(); sequence.episodeId = id();
    sequence.name = "滤镜"; sequence.language = "中文"; sequence.width = 320; sequence.height = 180;
    SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
    clip.sourceFrameCount = 100; clip.sourceIn = 5; clip.sourceOut = 90;
    sequence.videoTracks = {{id(), "画面", true, {clip}}}; QString error;
    QImage input(320, 180, QImage::Format_RGBA64); input.fill(Qt::red);
    for (int y = 50; y < 100; ++y) for (int x = 50; x < 100; ++x)
        reinterpret_cast<QRgba64*>(input.scanLine(y))[x] = QRgba64::fromRgba64(30000, 15000, 40000, 32768);
    for (const auto* kind : {"blur", "sharpen", "grain", "style"}) {
        auto effect = defaultSequenceVideoEffect(kind, 100, id()); effect.firstFrame = 10; effect.endFrame = 21;
        effect.parameters["strength"].keys = {{10, 0, "linear"}, {20, 1, "hold"}};
        sequence.videoTracks[0].clips[0].effects = {effect}; QByteArray bytes; EditSequenceDraft decoded;
        require(encodeEditSequence(sequence, &bytes, &error) && decodeEditSequence(bytes, &decoded, &error) && decoded == sequence, error);
        const auto document = QJsonDocument::fromJson(bytes).object(); require(document["formatVersion"] == 23, "filter format must be 23");
        for (int version : {17, 20, 21, 22, 25}) {
            auto forged = document; forged["formatVersion"] = version;
            require(!decodeEditSequence(QJsonDocument(forged).toJson(), &decoded, &error) && decoded == sequence, "forged filter version accepted/changed output");
        }
        auto invalid = effect; invalid.mode = "unknown"; require(!validateSequenceVideoEffects({invalid}, 100, &error), "invalid filter mode accepted");
        invalid = effect; invalid.parameters["strength"].value = std::numeric_limits<double>::infinity();
        require(!validateSequenceVideoEffects({invalid}, 100, &error), "nonfinite filter parameter");
        SequenceEffectLayer layer;
        for (int frame : {9, 10, 21}) require(renderSequenceVideoEffects(input, input.size(), input.rect(), frame, {effect}, &layer, &error)
            && layer.image == input, "filter range/zero key changed source");
        require(renderSequenceVideoEffects(input, input.size(), input.rect(), 20, {effect}, &layer, &error) && layer.image != input, "filter did not change actual pixels");
        effect.enabled = false; sequence.videoTracks[0].clips[0].effects = {effect};
        require(encodeEditSequence(sequence, &bytes, &error) && QJsonDocument::fromJson(bytes).object()["formatVersion"] == 23, "disabled filter lost format");
        require(renderSequenceVideoEffects(input, input.size(), input.rect(), 20, {effect}, &layer, &error) && layer.image == input, "disabled filter still active");
        EditSequenceDraft planned; sequence.lockedIds = {clip.id};
        require(!planSequenceVideoEffects(sequence, clip.id, {}, &planned, &error), "locked filter edits allowed"); sequence.lockedIds.clear();
    }
    auto style = defaultSequenceVideoEffect("style", 100, id()); style.firstFrame = 10; style.endFrame = 21;
    style.parameters["strength"].keys = {{10, 0, "linear"}, {20, 1, "hold"}}; SequenceEffectLayer layer;
    require(renderSequenceVideoEffects(input, input.size(), input.rect(), 15, {style}, &layer, &error), error);
    const auto p = pixel(layer.image, 200, 100);
    require(std::abs(int(p.red()) - std::lround((1 + .2126) / 2 * 65535)) <= 1
        && std::abs(int(p.green()) - std::lround(.2126 / 2 * 65535)) <= 1, "native-frame strength midpoint formula");
    auto grain = defaultSequenceVideoEffect("grain", 100, id()); grain.parameters["amount"].value = .3;
    QImage gray(320, 180, QImage::Format_RGBA64); gray.fill(QColor::fromRgbF(.5, .5, .5));
    SequenceEffectLayer first, repeated, reordered;
    require(renderSequenceVideoEffects(gray, gray.size(), gray.rect(), 15, {grain, style}, &first, &error)
        && renderSequenceVideoEffects(gray, gray.size(), gray.rect(), 30, {grain, style}, &layer, &error)
        && renderSequenceVideoEffects(gray, gray.size(), gray.rect(), 15, {grain, style}, &repeated, &error)
        && first.image == repeated.image && first.image != layer.image, "grain changed on random seeks or ignored native time");
    style.mode = "sepia";
    require(renderSequenceVideoEffects(gray, gray.size(), gray.rect(), 15, {style, grain}, &first, &error)
        && renderSequenceVideoEffects(gray, gray.size(), gray.rect(), 15, {grain, style}, &reordered, &error)
        && first.image != reordered.image, "effect ordering ignored");
    std::cout << "PASS format23/disabled/legacy guards, all filter pixels/range/locks, independent native midpoint, random grain and order\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { run(); return 0; } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
