#include "../src/project/editsequencecodec.h"
#include "../src/project/sequencevideoeffectcodec.h"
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
    s.name = "遮罩"; s.language = "中文"; s.frameRate = {25, 1}; s.width = 320; s.height = 180;
    SequenceVideoClip c; c.id = id(); c.source = {id(), QString(64, 'a'), id(), 0}; c.sourceRate = {25, 1};
    c.sourceFrameCount = 100; c.sourceIn = 10; c.sourceOut = 90; s.videoTracks = {{id(), "画面", true, {c}}};
    auto mask = defaultSequenceVideoEffect("mask", 100, id()); mask.enabled = false;
    mask.mask->keys = {{10, "linear", mask.mask->contours}, {50, "hold", mask.mask->contours}};
    mask.mask->keys[1].contours[0].points[1].setX(.5);
    QString error; QByteArray bytes;
    require(planSequenceVideoEffects(s, c.id, {mask}, &s, &error) && encodeEditSequence(s, &bytes, &error), error);
    auto object = QJsonDocument::fromJson(bytes).object(); require(object["formatVersion"] == 21, "disabled mask must require format21");
    EditSequenceDraft decoded; require(decodeEditSequence(bytes, &decoded, &error) && decoded == s, error);
    object["formatVersion"] = 20;
    require(!decodeEditSequence(QJsonDocument(object).toJson(), &decoded, &error) && decoded == s, "mask disguised as format20");
    auto missing = mask; missing.mask.reset(); require(!validateSequenceVideoEffects({missing}, 100, &error), "missing geometry accepted");
    auto other = defaultSequenceVideoEffect("colorGrade", 100, id()); other.mask = mask.mask;
    require(!validateSequenceVideoEffects({other}, 100, &error), "grade accepted hidden geometry");
    auto bad = mask; bad.mask->keys[1].contours[0].points.removeLast();
    require(!validateSequenceVideoEffects({bad}, 100, &error), "disabled mask bypassed topology validation");
    bad = mask; bad.parameters["feather"].value = .04;
    require(!validateSequenceVideoEffects({bad}, 100, &error), "unbounded feather accepted");
    auto json = sequenceVideoEffectsJson({mask}); auto entry = json[0].toObject(); entry.remove("mask"); json[0] = entry;
    bool rejected = false; try { (void)readSequenceVideoEffects(json); } catch (const std::exception&) { rejected = true; }
    require(rejected, "missing geometry passed strict codec");
    s.lockedIds = {c.id}; auto changed = mask; changed.mask->inverted = true; const auto original = s;
    require(!planSequenceVideoEffects(s, c.id, {changed}, &s, &error) && s == original, "locked mask was replaced");
    std::cout << "PASS format21, strict payload, disabled validation, bound topology and locked content\n";
}
void actual()
{
    QImage input(100, 80, QImage::Format_RGBA64); input.fill(QColor::fromRgba64(30000, 20000, 10000, 65535)); const auto original = input;
    auto mask = defaultSequenceVideoEffect("mask", 100, id()); mask.firstFrame = 10; mask.endFrame = 51;
    auto& shape = *mask.mask;
    shape.contours[0].points = {{0, 0}, {.5, 0}, {.5, 1}, {0, 1}};
    shape.keys = {{10, "linear", shape.contours}, {50, "hold", shape.contours}};
    for (auto& point : shape.keys[1].contours[0].points) point += QPointF(.5, 0);
    media::SequenceEffectLayer output; QString error;
    const auto render = [&](const QList<SequenceVideoEffect>& effects, qint64 frame) {
        require(media::renderSequenceVideoEffects(input, input.size(), input.rect(), frame, effects, &output, &error), error);
    };
    for (int frame : {10, 20, 30, 40, 50, 31, 10}) {
        render({mask}, frame); const double left = (frame - 10) / 80.;
        for (int y = 3; y < 77; ++y) for (int x = 0; x < 100; ++x) {
            const double px = (x + .5) / 100.; if (std::abs(px - left) < .02 || std::abs(px - left - .5) < .02) continue;
            const auto pixel = output.image.pixelColor(x, y).rgba64();
            require(pixel.alpha() == (px > left && px < left + .5 ? 65535 : 0)
                && pixel.red() == 30000 && pixel.green() == 20000 && pixel.blue() == 10000, "animated mask disagrees with independent region or changed RGB");
        }
    }
    render({mask}, 9); require(output.image == input, "before effect range changed");
    render({mask}, 51); require(output.image == input, "effect end is not exclusive");
    auto opacity = defaultSequenceVideoEffect("composite", 100, id()); opacity.parameters["opacity"].value = .5;
    mask.enabled = false; render({mask, opacity}, 30); require(output.image.pixelColor(5, 5).rgba64().alpha() == 32768, "mask disabled another effect");
    mask.enabled = true; mask.parameters["strength"].value = 0; render({mask}, 30); require(output.image == input, "zero strength failed to restore source");
    mask.parameters["strength"].value = 1; shape.keys.clear();
    shape.contours[0].points = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    shape.contours.append({id(), {{.2, .2}, {.4, .2}, {.4, .4}, {.2, .4}}});
    render({mask}, 30); const auto before = output.image;
    shape.contours[1].points = {{.2, .2}, {.5, .2}, {.5, .4}, {.2, .4}}; render({mask}, 30);
    for (int y = 0; y < 80; ++y) for (int x = 0; x < 100; ++x)
        require((output.image.pixelColor(x, y) != before.pixelColor(x, y)) == (x >= 40 && x < 50 && y >= 16 && y < 32), "local hole correction changed unrelated pixels");
    shape.inverted = true; mask.parameters["opacity"].value = .5; render({mask}, 30);
    require(output.image.pixelColor(30, 24).rgba64().alpha() == 32768 && output.image.pixelColor(80, 24).rgba64().alpha() == 0, "inverse or opacity lost");
    shape.inverted = false; mask.parameters["opacity"].value = 1; mask.parameters["feather"].value = .025; render({mask}, 30);
    // 80 像素短边的 2.5% 对应半径 2；孔洞左边界的五点窗口有两个不透明样本。
    require(std::abs(int(output.image.pixelColor(20, 24).rgba64().alpha()) - 26214) <= 1, "proportional feather is not two pixels");
    mask.parameters["feather"].value = 0; auto transform = defaultSequenceVideoEffect("transform", 100, id()); transform.parameters["x"].value = .1;
    render({mask, transform}, 30); const auto maskFirst = output.image; render({transform, mask}, 30);
    require(output.image != maskFirst && input == original, "mask processing order ignored or original changed");
    std::cout << "PASS native animation, half-open range, independent disable, inverse/feather/strength, local correction, stack order and original protection\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { model(); actual(); return 0; } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
