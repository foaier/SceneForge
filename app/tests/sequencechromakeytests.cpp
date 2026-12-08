#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideoeffectplan.h"
#include "../src/project/editsequencetiming.h"
#include "../src/media/sequenceeffectrender.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QImage>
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
QRgba64 pixel(const QImage& image, int x) { return reinterpret_cast<const QRgba64*>(image.constScanLine(0))[x]; }
void run()
{
    EditSequenceDraft sequence; sequence.sequenceId = id(); sequence.versionId = id(); sequence.revisionId = id(); sequence.episodeId = id();
    sequence.name = "色键"; sequence.language = "中文"; sequence.width = 320; sequence.height = 180;
    SequenceVideoClip clip; clip.id = id(); clip.source = {id(), QString(64, 'a'), id(), 0};
    clip.sourceFrameCount = 100; clip.sourceIn = 5; clip.sourceOut = 90;
    auto key = defaultSequenceVideoEffect("chromaKey", 100, id()); key.firstFrame = 10; key.endFrame = 21;
    key.parameters["strength"].keys = {{10, 0, "linear"}, {20, 1, "hold"}};
    clip.effects = {key}; sequence.videoTracks = {{id(), "前景", true, {clip}}};
    QString error; QByteArray bytes; EditSequenceDraft decoded;
    require(encodeEditSequence(sequence, &bytes, &error) && decodeEditSequence(bytes, &decoded, &error) && decoded == sequence, error);
    auto document = QJsonDocument::fromJson(bytes).object(); require(document["formatVersion"] == 22, "chroma key format not 22");
    for (int version : {17, 20, 21, 25}) {
        auto forged = document; forged["formatVersion"] = version; const auto unchanged = decoded;
        require(!decodeEditSequence(QJsonDocument(forged).toJson(), &decoded, &error) && decoded == unchanged, "forged version accepted or changed output");
    }
    sequence.videoTracks[0].clips[0].effects[0].enabled = false;
    require(encodeEditSequence(sequence, &bytes, &error) && QJsonDocument::fromJson(bytes).object()["formatVersion"] == 22, "disabled key dropped format semantics");
    for (const auto& name : key.parameters.keys()) {
        auto invalid = key; invalid.parameters[name].value = std::numeric_limits<double>::quiet_NaN();
        require(!validateSequenceVideoEffects({invalid}, 100, &error), "nonfinite key parameter accepted");
    }
    auto invalid = key; invalid.parameters["edge"].value = .04;
    require(!validateSequenceVideoEffects({invalid}, 100, &error), "oversize edge accepted");
    invalid = key; invalid.parameters.remove("softness"); require(!validateSequenceVideoEffects({invalid}, 100, &error), "missing key control accepted");
    auto planned = sequence; require(planSequenceVideoEffects(sequence, clip.id, {key}, &planned, &error), error);
    require(planned.videoTracks[0].clips[0].source == clip.source && planned.videoTracks[0].clips[0].sourceIn == 5
        && planned.videoTracks[0].clips[0].sourceOut == 90, "key changed original source/time");
    auto locked = sequence; locked.lockedIds = {clip.id}; const auto originalPlan = planned;
    require(!planSequenceVideoEffects(locked, clip.id, {key}, &planned, &error) && planned == originalPlan, "locked key edit changed output");

    QImage input(320, 180, QImage::Format_RGBA64); input.fill(Qt::green);
    for (int y = 0; y < input.height(); ++y) for (int x = 200; x < 260; ++x)
        reinterpret_cast<QRgba64*>(input.scanLine(y))[x] = QRgba64::fromRgba64(65535, 65535, 65535, 65535);
    const auto original = input.copy(); SequenceEffectLayer output;
    for (qint64 frame : {9, 10, 15, 20, 21}) {
        require(renderSequenceVideoEffects(input, input.size(), input.rect(), frame, {key}, &output, &error), error);
        const int expected = frame == 15 ? 32768 : frame == 20 ? 0 : 65535;
        require(std::abs(int(pixel(output.image, 20).alpha()) - expected) <= 1 && pixel(output.image, 220).alpha() == 65535,
            "native frame/half-open range or independent strength interpolation");
        QImage background(input.size(), QImage::Format_RGBA64); background.fill(Qt::blue);
        require(compositeSequenceEffectLayer(&background, output, &error), error);
        const auto combined = pixel(background, 20);
        require(std::abs(int(combined.green()) - expected) <= 1 && std::abs(int(combined.blue()) - (65535 - expected)) <= 1
            && pixel(background, 220).red() == 65535, "transparent result did not composite with blue lower layer");
    }
    auto crop = defaultSequenceVideoEffect("crop", 100, id()); crop.parameters["left"].value = .25;
    key.enabled = false;
    require(renderSequenceVideoEffects(input, input.size(), input.rect(), 20, {crop, key}, &output, &error)
        && pixel(output.image, 20).alpha() == 0 && pixel(output.image, 120).green() == 65535 && pixel(output.image, 120).alpha() == 65535,
        "disabling key changed prior crop or did not restore original green");
    require(input == original, "effect stack changed source pixels");
    std::cout << "PASS format22, disabled/legacy guards, validation/locks, native range/keyframes, independent lower-background blend and per-effect disable\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { run(); return 0; } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
