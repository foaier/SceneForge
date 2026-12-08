#include "../src/project/sequencevideomask.h"
#include "../src/project/sequencevideomaskcodec.h"
#include "../src/media/maskframe.h"
#include <QCoreApplication>
#include <QJsonArray>
#include <QUuid>
#include <cmath>
#include <iostream>
#include <source_location>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QString id() { return QUuid::createUuid().toString(QUuid::WithoutBraces); }
project::SequenceMaskContour box(double left, double right)
{ return {id(), {{left, .125}, {right, .125}, {right, .875}, {left, .875}}}; }
void animation()
{
    project::SequenceVideoMask mask; auto left = box(0, .25), right = box(.5, .75); right.id = left.id;
    mask.contours = {left}; mask.keys = {{0, "linear", {left}}, {20, "smooth", {right}}}; QString error;
    require(project::validateSequenceVideoMask(mask, 0, 21, &error), error);
    auto decoded = project::readSequenceVideoMask(project::sequenceVideoMaskJson(mask)); require(decoded == mask, "mask roundtrip lost values");
    auto badJson = project::sequenceVideoMaskJson(mask); badJson["unknown"] = true;
    bool rejected = false;
    try { decoded = project::readSequenceVideoMask(badJson); } catch (const std::invalid_argument&) { rejected = true; }
    require(rejected && decoded == mask, "unknown fields accepted or receiver changed");
    for (int invalid = 0; invalid < 4; ++invalid) {
        auto malformed = project::sequenceVideoMaskJson(mask);
        if (invalid == 0) malformed["inverted"] = "false";
        if (invalid == 1) {
            auto keys = malformed["keys"].toArray(); auto key = keys[0].toObject(); key["frame"] = .5; keys[0] = key; malformed["keys"] = keys;
        }
        if (invalid == 2 || invalid == 3) {
            auto contours = malformed["contours"].toArray(); auto contour = contours[0].toObject(); auto points = contour["points"].toArray();
            points[0] = invalid == 2 ? QJsonArray{5, 0} : QJsonArray{"0.1", .1}; contour["points"] = points; contours[0] = contour; malformed["contours"] = contours;
        }
        rejected = false;
        try { decoded = project::readSequenceVideoMask(malformed); } catch (const std::invalid_argument&) { rejected = true; }
        require(rejected && decoded == mask, "malformed mask field accepted or receiver changed");
    }
    QImage image(32, 24, QImage::Format_RGBA64); image.fill(Qt::white); QImage output;
    for (int frame : {0, 5, 10, 15, 20}) {
        const auto contours = project::sequenceVideoMaskContours(mask, frame);
        require(std::abs(contours[0][0].x() - double(frame) / 40) < 1e-12, "independent linear position");
        media::FrameMaskSettings settings; settings.contours = contours;
        require(media::applyFrameMask(image, settings, &output, &error), error);
        const int start = frame * 4 / 5;
        for (int x = 0; x < 32; ++x) require(output.pixelColor(x, 12).alpha() == (x >= start && x < start + 8 ? 255 : 0), "moving mask intermediate pixels");
    }
    mask.keys[0].interpolation = "smooth";
    require(std::abs(project::sequenceVideoMaskContours(mask, 5)[0][0].x() - .078125) < 1e-12, "independent smooth position");
    require(project::sequenceVideoMaskContours(mask, -1)[0] == left.points && project::sequenceVideoMaskContours(mask, 100)[0] == right.points, "nearest key clamp");
    auto hole = box(.55, .65); mask.keys[1].contours.append(hole);
    require(!project::validateSequenceVideoMask(mask, 0, 21, &error), "topology change silently morphed");
    mask.keys[0].interpolation = "hold"; require(project::validateSequenceVideoMask(mask, 0, 21, &error), error);
    require(project::sequenceVideoMaskContours(mask, 19).size() == 1 && project::sequenceVideoMaskContours(mask, 20).size() == 2, "held topology boundary");
    mask.keys[1].frame = 0; require(!project::validateSequenceVideoMask(mask, 0, 21, &error), "duplicate keys accepted");
    auto outer = box(0, .8), movedOuter = box(.1, .9), inner = box(.25, .4), movedInner = box(.3, .45);
    movedOuter.id = outer.id; movedInner.id = inner.id;
    mask.contours = {outer, inner}; mask.keys = {{0, "linear", {outer, inner}}, {20, "linear", {movedInner, movedOuter}}};
    require(project::validateSequenceVideoMask(mask, 0, 21, &error), error);
    const auto reordered = project::sequenceVideoMaskContours(mask, 10);
    require(std::abs(reordered[0][0].x() - .05) < 1e-12 && std::abs(reordered[1][0].x() - .275) < 1e-12,
        "reordered contours matched by list position instead of identity");
    std::cout << "PASS independent linear/smooth/hold geometry, actual intermediate pixels, clamp and explicit topology changes\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { animation(); return 0; } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
