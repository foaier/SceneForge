#include "../src/media/colorgradeframe.h"
#include <QColorSpace>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
QImage fixture()
{
    QImage image(256, 2, QImage::Format_RGBA64); image.setColorSpace(QColorSpace::SRgb);
    for (int y = 0; y < 2; ++y) {
        auto* pixels = reinterpret_cast<QRgba64*>(image.scanLine(y));
        for (int x = 0; x < 256; ++x) pixels[x] = QRgba64::fromRgba64(quint16(x * 257), quint16((255 - x) * 257),
            quint16(x * 127), y ? quint16(x * 257) : 65535);
    }
    return image;
}
double linear(double encoded) { return encoded <= .04045 ? encoded / 12.92 : std::pow((encoded + .055) / 1.055, 2.4); }
double encoded(double value) {
    value = std::clamp(value, 0., 1.);
    return value <= .0031308 ? 12.92 * value : 1.055 * std::pow(value, 1 / 2.4) - .055;
}
void verify(const QImage& input, const QImage& result, const auto& expected)
{
    require(result.colorSpace() == input.colorSpace() && result.size() == input.size(), "image metadata changed");
    for (int y = 0; y < input.height(); ++y) {
        const auto* before = reinterpret_cast<const QRgba64*>(input.constScanLine(y));
        const auto* after = reinterpret_cast<const QRgba64*>(result.constScanLine(y));
        for (int x = 0; x < input.width(); ++x) {
            require(before[x].alpha() == after[x].alpha(), "grading changed alpha");
            if (!before[x].alpha()) { require(before[x] == after[x], "hidden transparent RGB changed"); continue; }
            const auto wanted = expected(before[x]); const std::array<quint16, 3> actual{after[x].red(), after[x].green(), after[x].blue()};
            for (size_t c = 0; c < actual.size(); ++c)
                require(std::abs(int(actual[c]) - std::lround(wanted[c] * 65535)) <= 1, "independent grading oracle mismatch");
        }
    }
}
void grading()
{
    const auto input = fixture(), original = input.copy(); QImage result; QString error; ColorGradeSettings s;
    require(gradeDisplayFrame(input, s, &result, &error) && result == input, "neutral grading is not exact identity");
    s.exposure = 1;
    require(gradeDisplayFrame(input, s, &result, &error), "exposure failed");
    verify(input, result, [](QRgba64 p) { return std::array<double, 3>{encoded(2 * linear(p.red() / 65535.)),
        encoded(2 * linear(p.green() / 65535.)), encoded(2 * linear(p.blue() / 65535.))}; });
    s = {}; s.saturation = 0;
    require(gradeDisplayFrame(input, s, &result, &error), "desaturation failed");
    verify(input, result, [](QRgba64 p) { const auto value = encoded(.2126 * linear(p.red() / 65535.)
        + .7152 * linear(p.green() / 65535.) + .0722 * linear(p.blue() / 65535.)); return std::array<double, 3>{value, value, value}; });
    s = {}; s.temperature = 1; s.tint = -.5; s.balance = {.8, 1.2, .9}; s.contrast = .7; s.strength = .4;
    require(gradeDisplayFrame(input, s, &result, &error), "balance failed");
    verify(input, result, [](QRgba64 p) {
        const std::array<double, 3> codes{p.red() / 65535., p.green() / 65535., p.blue() / 65535.};
        const std::array<double, 3> gains{std::pow(2., .375) * .8, std::pow(2., .25) * 1.2, std::pow(2., -.625) * .9};
        std::array<double, 3> out;
        for (size_t c = 0; c < out.size(); ++c) out[c] = codes[c] * .6 + encoded(.18 + (linear(codes[c]) * gains[c] - .18) * .7) * .4;
        return out;
    });
    s = {}; s.curve = {.1, .4, .9};
    require(gradeDisplayFrame(input, s, &result, &error), "curve failed");
    verify(input, result, [](QRgba64 p) {
        const auto v = [](double x) { return x < .25 ? x * .4 : x < .5 ? .1 + (x - .25) * 1.2
            : x < .75 ? .4 + (x - .5) * 2 : .9 + (x - .75) * .4; };
        return std::array<double, 3>{v(p.red() / 65535.), v(p.green() / 65535.), v(p.blue() / 65535.)};
    });
    s.strength = 0; require(gradeDisplayFrame(input, s, &result, &error) && result == input && input == original, "disabled grade changed original");
    std::cout << "PASS exact neutral/off, independent exposure, luminance, balance/temperature/tint/contrast/strength and RGB curve; source/alpha unchanged\n";
}
void invalid()
{
    const auto input = fixture(); QImage result(1, 1, QImage::Format_RGB32); result.fill(Qt::red); const auto sentinel = result;
    QString error;
    for (int scenario = 0; scenario < 8; ++scenario) {
        ColorGradeSettings s;
        if (scenario == 0) s.exposure = 9;
        if (scenario == 1) s.temperature = std::numeric_limits<double>::infinity();
        if (scenario == 2) s.tint = -2;
        if (scenario == 3) s.balance[0] = -1;
        if (scenario == 4) s.contrast = std::numeric_limits<double>::quiet_NaN();
        if (scenario == 5) s.saturation = 4;
        if (scenario == 6) s.curve[2] = 2;
        if (scenario == 7) s.strength = -1;
        require(!gradeDisplayFrame(input, s, &result, &error) && !error.isEmpty() && result == sentinel, "invalid grade changed output");
    }
    auto p3 = input; p3.setColorSpace(QColorSpace::DisplayP3);
    require(!gradeDisplayFrame(p3, {}, &result, &error) && result == sentinel, "unconverted color accepted");
    require(!gradeDisplayFrame(input.convertToFormat(QImage::Format_ARGB32), {}, &result, &error) && result == sentinel, "wrong precision accepted");
    require(!gradeDisplayFrame(QImage(8193, 1, QImage::Format_RGBA64), {}, &result, &error) && result == sentinel, "unsupported frame extent accepted");
    std::atomic_bool cancel{true};
    require(!gradeDisplayFrame(input, {}, &result, &error, &cancel) && result == sentinel, "cancel changed output");
    std::cout << "PASS invalid/nonfinite controls, wrong precision/color space and cancellation preserve receiver\n";
}
}
int main()
{
    try { grading(); invalid(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
