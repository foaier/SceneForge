#include "../src/media/maskframe.h"
#include <QCoreApplication>
#include <QColorSpace>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QPolygonF box(double left, double top, double right, double bottom)
{ return {{left, top}, {right, top}, {right, bottom}, {left, bottom}}; }
void geometry()
{
    QImage image(32, 24, QImage::Format_RGBA64); image.fill(QColor::fromRgba64(15000, 25000, 35000, 40000)); image.setColorSpace(QColorSpace::SRgb);
    const auto original = image; FrameMaskSettings settings; settings.contours = {box(0, 0, 1, 1)}; QImage result; QString error;
    require(applyFrameMask(image, settings, &result, &error) && result == image && result.colorSpace() == image.colorSpace(), error);
    settings.contours.append(box(.25, .25, .75, .75));
    require(applyFrameMask(image, settings, &result, &error), error);
    for (int y = 0; y < 24; ++y) for (int x = 0; x < 32; ++x) {
        const auto pixel = result.pixelColor(x, y).rgba64(); const bool hole = x >= 8 && x < 24 && y >= 6 && y < 18;
        require(pixel.alpha() == (hole ? 0 : 40000) && pixel.red() == 15000 && pixel.green() == 25000 && pixel.blue() == 35000,
            "hole coverage or unchanged hidden RGB");
    }
    const auto beforeCorrection = result;
    auto corrected = settings; corrected.contours[1] = box(.25, .25, .5, .75);
    require(applyFrameMask(image, corrected, &result, &error), error);
    for (int y = 0; y < 24; ++y) for (int x = 0; x < 32; ++x) {
        const bool shouldChange = x >= 16 && x < 24 && y >= 6 && y < 18;
        require((result.pixelColor(x, y) != beforeCorrection.pixelColor(x, y)) == shouldChange,
            "local hole correction changed unrelated pixels");
    }
    settings.inverted = true; settings.opacity = .5; settings.strength = .5;
    require(applyFrameMask(image, settings, &result, &error) && result.pixelColor(16, 12).rgba64().alpha() == 30000
        && result.pixelColor(2, 2).rgba64().alpha() == 20000, "inverted mask opacity/strength");
    settings = {}; settings.contours = {{{.125, .125}, {.875, .125}, {.875, .375}, {.375, .375}, {.375, .875}, {.125, .875}}};
    require(applyFrameMask(image, settings, &result, &error), error);
    require(result.pixelColor(5, 18).rgba64().alpha() == 40000 && result.pixelColor(25, 5).rgba64().alpha() == 40000
        && result.pixelColor(25, 18).alpha() == 0, "concave region became convex");
    settings.strength = 0; require(applyFrameMask(image, settings, &result, &error) && result == image && image == original, "zero strength or source modified");
    std::cout << "PASS full mask, concave contours/holes, local correction, inversion, opacity/strength, metadata/hidden RGB and original preservation\n";
}
void featherAndFailures()
{
    QImage input(16, 16, QImage::Format_RGBA64); input.fill(Qt::white); FrameMaskSettings settings;
    settings.contours = {box(0, 0, .5, 1)}; settings.featherRadius = 2; QImage output; QString error;
    require(applyFrameMask(input, settings, &output, &error), error);
    for (int x = 0; x < 16; ++x) {
        int count = 0; for (int offset = -2; offset <= 2; ++offset) if (std::clamp(x + offset, 0, 15) < 8) ++count;
        require(output.pixelColor(x, 8).rgba64().alpha() == std::lround(65535. * count / 5), "independent feather window differs");
    }
    const auto saved = output;
    std::atomic_bool cancelled{true}; require(!applyFrameMask(input, settings, &output, &error, &cancelled) && output == saved, "cancelled output changed");
    for (int scenario = 0; scenario < 5; ++scenario) {
        auto bad = settings;
        if (scenario == 0) bad.contours.clear();
        if (scenario == 1) bad.contours[0][0].setX(std::numeric_limits<double>::quiet_NaN());
        if (scenario == 2) bad.featherRadius = 129;
        if (scenario == 3) bad.opacity = -1;
        if (scenario == 4) bad.contours[0].removeLast(), bad.contours[0].removeLast();
        require(!applyFrameMask(input, bad, &output, &error) && output == saved, "invalid mask altered receiver");
    }
    std::cout << "PASS independent edge-extended feather, cancellation and invalid geometry/value atomicity\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { geometry(); featherAndFailures(); return 0; } catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
