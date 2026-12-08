#include "../src/media/framecolorsample.h"
#include <QCoreApplication>
#include <QColorSpace>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
void run()
{
    QImage image(4, 2, QImage::Format_RGBA64); image.setColorSpace(QColorSpace::SRgb); image.fill(Qt::green);
    auto* row = reinterpret_cast<QRgba64*>(image.scanLine(0));
    row[0] = QRgba64::fromRgba64(65535, 0, 0, 65535); row[1] = QRgba64::fromRgba64(0, 0, 65535, 21845);
    row[2] = QRgba64::fromRgba64(1000, 2000, 3000, 0); row[3] = QRgba64::fromRgba64(65535, 65535, 65535, 0);
    FrameColorSample result; QString error;
    require(sampleDisplayColor(image, {0, 0, 1, .5}, &result, &error), "region sampling failed");
    require(result.pixels == QRect(0, 0, 4, 1) && result.visiblePixels == 2
        && std::abs(result.color[0] - .75) < 1e-12 && result.color[1] == 0 && std::abs(result.color[2] - .25) < 1e-12,
        "independent alpha-weighted red/blue mixture or transparent exclusion");
    require(sampleDisplayColor(image, {.26, .1, .01, .01}, &result, &error) && result.pixels == QRect(1, 0, 1, 1)
        && result.visiblePixels == 1 && result.color == std::array<double, 3>{0, 0, 1}, "subpixel region did not select touched pixel");
    require(sampleDisplayColor(image, {0, .5, 1, .5}, &result, &error) && result.pixels == QRect(0, 1, 4, 1)
        && result.visiblePixels == 4 && result.color == std::array<double, 3>{0, 1, 0}, "bottom/right border selection");
    const auto before = result; const auto original = image.copy();
    const double nan = std::numeric_limits<double>::quiet_NaN();
    for (const auto& region : {QRectF(-.1, 0, .2, .2), QRectF(0, 0, 0, 1), QRectF(.9, 0, .2, 1), QRectF(0, 0, 1, 1.1), QRectF(nan, 0, 1, 1), QRectF(0, 0, nan, 1)})
        require(!sampleDisplayColor(image, region, &result, &error) && result == before && !error.isEmpty(), "invalid region changed output");
    require(!sampleDisplayColor(image, {.5, 0, .5, .5}, &result, &error) && result == before, "transparent-only region fabricated a color");
    std::atomic_bool cancelled{true};
    require(!sampleDisplayColor(image, {0, 0, 1, 1}, &result, &error, &cancelled) && result == before, "cancelled sample published result");
    image.setColorSpace(QColorSpace::DisplayP3);
    require(!sampleDisplayColor(image, {0, 0, 1, 1}, &result, &error) && result == before, "non-display colors accepted");
    image.setColorSpace(QColorSpace::SRgb);
    require(image == original && !sampleDisplayColor(image.convertToFormat(QImage::Format_ARGB32), {0, 0, 1, 1}, &result, &error), "sample changed input or accepted 8-bit input");
    std::cout << "PASS bounded display-region sampling, independent alpha weights, pixel bounds, transparent rejection, color/format checks and cancellation\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { run(); return 0; } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
