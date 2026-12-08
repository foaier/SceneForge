#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideoeffectplan.h"
#include "../src/media/sequenceeffectrender.h"
#include <QCoreApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUuid>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
using namespace sceneforge::project;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
void model()
{
    EditSequenceDraft s; s.sequenceId = id(); s.versionId = id(); s.revisionId = id(); s.episodeId = id();
    s.name = "调色"; s.language = "中文"; s.frameRate = {25, 1}; s.width = 320; s.height = 180;
    SequenceVideoClip c; c.id = id(); c.source = {id(), QString(64, 'a'), id(), 0}; c.sourceRate = {25, 1};
    c.sourceFrameCount = 100; c.sourceIn = 10; c.sourceOut = 90;
    s.videoTracks = {{id(), "画面", true, {c}}}; QString error; QByteArray bytes;
    auto grade = defaultSequenceVideoEffect("colorGrade", 100, id()); grade.enabled = false;
    grade.parameters["exposure"].keys = {{10, -1, "linear"}, {50, 2, "hold"}};
    require(planSequenceVideoEffects(s, c.id, {grade}, &s, &error) && encodeEditSequence(s, &bytes, &error), error);
    auto object = QJsonDocument::fromJson(bytes).object(); require(object["formatVersion"] == 20, "disabled grade must still require format20");
    EditSequenceDraft decoded; require(decodeEditSequence(bytes, &decoded, &error) && decoded == s, error);
    object["formatVersion"] = 19;
    require(!decodeEditSequence(QJsonDocument(object).toJson(), &decoded, &error) && decoded == s, "grade disguised as format19");
    grade.mode = "normal"; require(!validateSequenceVideoEffects({grade}, 100, &error), "grade accepted composite mode");
    grade.mode.clear(); grade.parameters["exposure"].value = 9;
    require(!validateSequenceVideoEffects({grade}, 100, &error), "out of range exposure accepted");
    std::cout << "PASS strict format20, disabled effects, atomic decode and grade parameter/mode bounds\n";
}
void actual()
{
    QImage input(12, 8, QImage::Format_RGBA64); input.fill(QColor::fromRgba64(30000, 20000, 10000, 65535)); const auto original = input;
    auto grade = defaultSequenceVideoEffect("colorGrade", 100, id());
    grade.firstFrame = 10; grade.endFrame = 51; grade.parameters["exposure"].keys = {{10, 0, "linear"}, {50, 2, "hold"}};
    auto opacity = defaultSequenceVideoEffect("composite", 100, id()); opacity.parameters["opacity"].value = .5;
    media::SequenceEffectLayer output; QString error;
    const auto render = [&](const QList<SequenceVideoEffect>& effects, qint64 frame) {
        require(media::renderSequenceVideoEffects(input, input.size(), input.rect(), frame, effects, &output, &error), error);
    };
    const auto exposed = [](double encoded, double exposure) {
        const double v = encoded / 65535, linear = (v <= .04045 ? v / 12.92 : std::pow((v + .055) / 1.055, 2.4)) * std::pow(2., exposure);
        return std::lround(std::min(1., linear <= .0031308 ? 12.92 * linear : 1.055 * std::pow(linear, 1 / 2.4) - .055) * 65535);
    };
    for (int frame : {10, 20, 30, 40, 50, 31}) {
        render({grade, opacity}, frame); const auto pixel = output.image.pixelColor(4, 4).rgba64();
        require(std::abs(int(pixel.red()) - exposed(30000, (frame - 10) / 20.)) <= 2
            && std::abs(int(pixel.green()) - exposed(20000, (frame - 10) / 20.)) <= 2
            && std::abs(int(pixel.blue()) - exposed(10000, (frame - 10) / 20.)) <= 2 && pixel.alpha() == 32768,
            "native-time keyframe exposure and independently preserved opacity");
    }
    render({grade}, 9); require(output.image == input, "before range changed");
    render({grade}, 51); require(output.image == input, "half-open range changed");
    grade.enabled = false; render({grade}, 30); require(output.image == input, "disabled grade changed image");
    grade.enabled = true; grade.parameters["strength"].value = 0; render({grade}, 30); require(output.image == input, "zero strength changed image");
    grade.parameters["strength"].value = 1;
    auto other = defaultSequenceVideoEffect("colorGrade", 100, id()); other.parameters["curve50"].value = .8;
    render({grade, other}, 30); const auto firstOrder = output.image; render({other, grade}, 30);
    require(firstOrder != output.image && input == original, "effect order ignored or original changed");
    std::cout << "PASS actual exposure intermediate frames, range, disabled/zero restoration, independent alpha and ordered grades\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { model(); actual(); return 0; } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
