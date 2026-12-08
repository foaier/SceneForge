#include "../src/project/maskgeometrycontroller.h"
#include "../src/project/sequencevideomaskcodec.h"
#include <QCoreApplication>
#include <QImage>
#include <QJsonObject>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge::project;
namespace {
void require(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
void run()
{
    MaskGeometryController controller;
    const auto box = controller.newContour("rectangle"), second = controller.newContour("rectangle"), ellipse = controller.newContour("ellipse");
    require(!box.isEmpty() && box["id"] != second["id"] && ellipse["points"].toList().size() == 32
        && controller.newContour("unsupported").isEmpty(), "contour templates or identity");
    auto mask = readSequenceVideoMask(QJsonObject::fromVariantMap({{"contours", QVariantList{box, second}}, {"keys", QVariantList{}}, {"inverted", false}}));
    mask.contours[0].points = {{0, 0}, {1, 0}, {1, 1}, {0, 1}};
    mask.contours[1].points = {{.1, .2}, {.3, .2}, {.3, .4}, {.1, .4}};
    mask.keys = {{10, "linear", mask.contours}, {50, "hold", mask.contours}};
    for (auto& point : mask.keys[1].contours[1].points) point += QPointF(.4, .2);
    std::swap(mask.keys[1].contours[0], mask.keys[1].contours[1]);
    const auto original = sequenceVideoMaskJson(mask).toVariantMap();
    auto result = controller.sample(original, 30, 10, 60, 2);
    require(result["ready"].toBool(), "valid animated mask rejected");
    const auto shapes = result["contours"].toList();
    require(shapes[0].toMap()["id"] == box["id"] && shapes[1].toMap()["id"] == second["id"], "sample identity does not match interpolated vertices");
    const auto point = shapes[1].toMap()["points"].toList()[0].toList();
    require(std::abs(point[0].toDouble() - .3) < 1e-12 && std::abs(point[1].toDouble() - .3) < 1e-12, "independent middle shape coordinate");
    const auto url = result["preview"].toString(); auto image = QImage::fromData(QByteArray::fromBase64(url.mid(url.indexOf(',') + 1).toLatin1()), "PNG");
    require(image.size() == QSize(384, 192) && image.pixelColor(20, 20).alpha() == 255
        && image.pixelColor(150, 75).alpha() == 0, "mask preview did not preserve hole or aspect");
    result = controller.sample(original, 50, 10, 60, .5);
    require(result["ready"].toBool() && result["contours"].toList()[0].toMap()["id"] == second["id"], "exact key identity order mismatches evaluated shape");
    for (double at : {-1., 9., 60., 30.5, std::numeric_limits<double>::infinity()})
        require(!controller.sample(original, at, 10, 60, 2)["ready"].toBool(), "invalid frame accepted");
    require(!controller.sample(original, 30, 10, 60, 0)["ready"].toBool(), "invalid aspect accepted");
    auto invalid = original; invalid["inverted"] = "false";
    require(!controller.sample(invalid, 30, 10, 60, 2)["ready"].toBool(), "malformed boolean accepted");
    invalid = original; invalid["keys"] = QVariantList{QVariantMap{{"frame", 30}}};
    require(!controller.sample(invalid, 30, 10, 60, 2)["ready"].toBool() && sequenceVideoMaskJson(mask).toVariantMap() == original, "invalid edit altered source");
    std::cout << "PASS shape templates, identities across key order, actual mask thumbnail/holes, aspect and invalid edits\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { run(); return 0; } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
