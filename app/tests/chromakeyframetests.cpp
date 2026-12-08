#include "../src/media/chromakeyframe.h"
#include <QCoreApplication>
#include <QColorSpace>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const char* text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error(std::to_string(at.line()) + ": " + text); }
QRgba64 pixel(const QImage& image, int x, int y) { return reinterpret_cast<const QRgba64*>(image.constScanLine(y))[x]; }
void set(QImage& image, int x, int y, QRgba64 value) { reinterpret_cast<QRgba64*>(image.scanLine(y))[x] = value; }
void run()
{
    const auto green = QRgba64::fromRgba64(0, 65535, 0, 65535), white = QRgba64::fromRgba64(65535, 65535, 65535, 65535);
    QImage input(9, 7, QImage::Format_RGBA64); input.setColorSpace(QColorSpace::SRgb); input.fill(QColor::fromRgba64(green));
    for (int y = 2; y <= 4; ++y) for (int x = 3; x <= 5; ++x) set(input, x, y, white);
    const auto before = input.copy(); QImage result; QString error; ChromaKeySettings settings;
    settings.similarity = .01; settings.softness = 0;
    require(keyDisplayFrame(input, settings, &result, &error), "basic key failed");
    require(result.colorSpace() == input.colorSpace() && input == before, "color tag or original changed");
    for (int y = 0; y < 7; ++y) for (int x = 0; x < 9; ++x) {
        const bool inside = x >= 3 && x <= 5 && y >= 2 && y <= 4;
        const auto value = pixel(result, x, y);
        require(value.alpha() == (inside ? 65535 : 0), "foreground/background matte");
        require(value.red() == pixel(input, x, y).red() && value.green() == pixel(input, x, y).green(), "zero-spill changed RGB");
        // 以蓝色下层独立合成，绿幕处须为纯蓝，白色主体须保留白色。
        const double alpha = value.alpha() / 65535.;
        const auto red = value.red() * alpha, blue = value.blue() * alpha + 65535 * (1 - alpha);
        require(red == (inside ? 65535 : 0) && blue == 65535, "background composite expectation");
    }
    for (int radius : {-2, -1, 1, 2, 128, -128}) {
        settings.edgeRadius = radius;
        require(keyDisplayFrame(input, settings, &result, &error), "edge control failed");
        for (int y = 0; y < 7; ++y) for (int x = 0; x < 9; ++x) {
            const int distance = std::abs(radius);
            // 独立矩形几何推导，验证扩张／收缩方向、幅度和大于画幅的半径。
            const bool visible = radius > 0 ? x >= 3 - distance && x <= 5 + distance && y >= 2 - distance && y <= 4 + distance
                : x >= 3 + distance && x <= 5 - distance && y >= 2 + distance && y <= 4 - distance;
            require(pixel(result, x, y).alpha() == (visible ? 65535 : 0), "edge matte differs from geometric reference");
        }
    }
    settings.edgeRadius = 0; settings.featherRadius = 1;
    require(keyDisplayFrame(input, settings, &result, &error), "feather failed");
    require(std::abs(int(pixel(result, 2, 1).alpha()) - 7282) <= 1 && pixel(result, 4, 3).alpha() == 65535
        && pixel(result, 0, 0).alpha() == 0, "independent nine-pixel feather coverage");
    settings.featherRadius = 0; settings.strength = .25;
    require(keyDisplayFrame(input, settings, &result, &error) && std::abs(int(pixel(result, 0, 0).alpha()) - 49151) <= 1, "effect strength did not interpolate original alpha");
    settings.strength = 0; settings.spill = 1; settings.edgeRadius = 8; settings.featherRadius = 4;
    require(keyDisplayFrame(input, settings, &result, &error) && result == input, "zero strength not exact");

    QImage edge(2, 1, QImage::Format_RGBA64); set(edge, 0, 0, QRgba64::fromRgba64(0, 32768, 0, 40000));
    set(edge, 1, 0, QRgba64::fromRgba64(1234, 60000, 2345, 0)); const auto edgeBefore = edge.copy();
    settings = {}; settings.similarity = 0; settings.softness = 1 / std::sqrt(3.); settings.spill = 1;
    require(keyDisplayFrame(edge, settings, &result, &error), "soft edge key failed");
    require(std::abs(int(pixel(result, 0, 0).alpha()) - 20000) <= 2 && std::abs(int(pixel(result, 0, 0).green()) - 16384) <= 2,
        "half-distance softness/green spill or source alpha multiplication");
    require(pixel(result, 1, 0) == pixel(edge, 1, 0) && edge == edgeBefore, "hidden transparent RGB or input changed");
    settings.spill = 0; require(keyDisplayFrame(edge, settings, &result, &error) && pixel(result, 0, 0).green() == 32768, "disabled despill changed color");
    settings = {}; settings.color = {0, 0, 1}; QImage blue(1, 1, QImage::Format_RGBA64); blue.fill(Qt::blue);
    require(keyDisplayFrame(blue, settings, &result, &error) && pixel(result, 0, 0).alpha() == 0, "blue key unsupported");
    settings.color = {0, 0, 0}; blue.fill(Qt::black);
    require(keyDisplayFrame(blue, settings, &result, &error) && pixel(result, 0, 0).alpha() == 0, "black key unsupported");
    const auto retained = result;
    for (double value : {-1., 2., std::numeric_limits<double>::quiet_NaN()}) {
        settings.similarity = value; require(!keyDisplayFrame(input, settings, &result, &error) && result == retained && !error.isEmpty(), "invalid settings changed output");
    }
    settings = {}; std::atomic_bool stop{true};
    require(!keyDisplayFrame(input, settings, &result, &error, &stop) && result == retained, "cancel not atomic");
    auto wrong = input; wrong.setColorSpace(QColorSpace::DisplayP3);
    require(!keyDisplayFrame(wrong, settings, &result, &error) && result == retained, "wrong color space accepted");
    require(!keyDisplayFrame(input.convertToFormat(QImage::Format_ARGB32), settings, &result, &error) && result == retained, "wrong pixel format accepted");
    settings.edgeRadius = 129; require(!keyDisplayFrame(input, settings, &result, &error), "oversize edge radius accepted");
    std::cout << "PASS RGBA64 chroma key, independent foreground/background composite, geometric edge controls, feather, alpha/spill, no-op, guards and cancellation\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { run(); return 0; } catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
