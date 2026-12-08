#include "../src/media/blurframe.h"
#include "../src/media/sharpenframe.h"
#include "../src/media/grainframe.h"
#include "../src/media/styleframe.h"
#include <QCoreApplication>
#include <QColorSpace>
#include <array>
#include <cmath>
#include <iostream>
#include <limits>
#include <source_location>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& text, std::source_location at = std::source_location::current())
{ if (!ok) throw std::runtime_error((QString::number(at.line()) + ": " + text).toStdString()); }
QRgba64 pixel(const QImage& image, int x, int y) { return reinterpret_cast<const QRgba64*>(image.constScanLine(y))[x]; }
void set(QImage& image, int x, int y, QRgba64 value) { reinterpret_cast<QRgba64*>(image.scanLine(y))[x] = value; }
void blurAndSharpen()
{
    QString error; QImage source(15, 15, QImage::Format_RGBA64); source.fill(QColor::fromRgba64(0, 0, 0, 65535));
    set(source, 7, 7, QRgba64::fromRgba64(65535, 65535, 65535, 65535)); const auto original = source.copy(); QImage out;
    require(blurDisplayFrame(source, {1, 1}, &out, &error), error);
    // sigma=1 的独立二维脉冲参考：[1,5,6,5,1]/18 的外积；不调用被测滤波器生成预期。
    const std::array<double, 5> weights{1./18, 5./18, 6./18, 5./18, 1./18};
    for (int y = 0; y < 15; ++y) for (int x = 0; x < 15; ++x) {
        const int expected = std::abs(x - 7) <= 2 && std::abs(y - 7) <= 2 ? int(std::lround(weights[x - 5] * weights[y - 5] * 65535)) : 0;
        require(std::abs(int(pixel(out, x, y).red()) - expected) <= 1 && pixel(out, x, y).alpha() == 65535, "independent blur impulse or alpha");
    }
    QImage before, after; require(blurDisplayFrame(source, {.57734, 1}, &before, &error)
        && blurDisplayFrame(source, {.57736, 1}, &after, &error), error);
    require(std::abs(int(pixel(before, 7, 7).red()) - int(pixel(after, 7, 7).red())) < 5, "fractional blur radius jumped");
    QImage edges(9, 9, QImage::Format_RGBA64); edges.fill(QColor::fromRgba64(65535, 0, 0, 0));
    set(edges, 4, 4, QRgba64::fromRgba64(0, 0, 65535, 65535));
    require(blurDisplayFrame(edges, {1, 1}, &out, &error), error);
    require(pixel(out, 3, 4).alpha() > 0 && pixel(out, 3, 4).red() == 0 && pixel(out, 3, 4).blue() == 65535,
        "hidden red leaked into blue transparent blur edge");
    QImage constant(3, 2, QImage::Format_RGBA64); constant.fill(QColor::fromRgba64(10000, 20000, 30000, 22000));
    require(blurDisplayFrame(constant, {128, 1}, &out, &error) && out == constant, "large blur radius changed constant or boundary extension");
    require(blurDisplayFrame(source, {1, 0}, &out, &error) && out == source && source == original, "zero strength or source mutated");

    source.fill(QColor::fromRgba64(26214, 26214, 26214, 65535)); set(source, 7, 7, QRgba64::fromRgba64(39321, 39321, 39321, 65535));
    require(sharpenDisplayFrame(source, {1, 1, 0, .5}, &out, &error), error);
    const auto expected = std::lround((.6 + (.6 - (.4 + .2 / 9)) * .5) * 65535);
    require(std::abs(int(pixel(out, 7, 7).red()) - expected) <= 1, "independent unsharp mask formula");
    require(sharpenDisplayFrame(source, {1, 1, .2, 1}, &out, &error) && out == source, "threshold did not preserve small detail");
    set(source, 0, 0, QRgba64::fromRgba64(15000, 50000, 12000, 0));
    set(source, 8, 8, QRgba64::fromRgba64(32000, 28000, 22000, 23000));
    require(sharpenDisplayFrame(source, {1, 4, 0, 1}, &out, &error), error);
    for (int y = 0; y < 15; ++y) for (int x = 0; x < 15; ++x) require(pixel(out, x, y).alpha() == pixel(source, x, y).alpha(), "sharpen changed alpha");
    require(pixel(out, 0, 0) == pixel(source, 0, 0), "sharpen changed hidden RGB");
    std::cout << "PASS independent blur kernel/edge/alpha, smooth radius, hidden-color isolation, unsharp formula/threshold and source preservation\n";
}
void grainAndStyles()
{
    QString error; QImage source(256, 128, QImage::Format_RGBA64); source.fill(QColor::fromRgba64(32768, 32768, 32768, 40000));
    const auto original = source.copy(); GrainSettings settings{.1, 1, 1, false, 123, 50}; QImage grain, again;
    require(grainDisplayFrame(source, settings, &grain, &error) && grainDisplayFrame(source, settings, &again, &error) && grain == again, "grain repeat differs");
    double sum = 0, square = 0;
    for (int y = 0; y < source.height(); ++y) for (int x = 0; x < source.width(); ++x) {
        const auto p = pixel(grain, x, y); const double noise = (int(p.red()) - 32768) / 65535.; sum += noise; square += noise * noise;
        require(p.red() == p.green() && p.red() == p.blue() && p.alpha() == 40000 && std::abs(noise) <= .10002, "mono grain channels/alpha/bounds");
    }
    require(std::abs(sum / (256 * 128)) < .002 && square / (256 * 128) > .003, "grain distribution is empty or biased");
    settings.frame = 51; require(grainDisplayFrame(source, settings, &again, &error) && grain != again, "grain ignored native frame");
    settings.frame = 50; require(grainDisplayFrame(source, settings, &again, &error) && grain == again, "random seek changed grain");
    settings.seed = 321; require(grainDisplayFrame(source, settings, &again, &error) && grain != again, "grain ignored effect seed");
    settings.colored = true; settings.size = 8.5;
    require(grainDisplayFrame(source, settings, &again, &error) && pixel(again, 20, 20).red() != pixel(again, 20, 20).green(), "colored grain ignored channels");
    settings.strength = 0; require(grainDisplayFrame(source, settings, &again, &error) && again == original && source == original, "grain bypass/source changed");
    QImage color(2, 1, QImage::Format_RGBA64); set(color, 0, 0, QRgba64::fromRgba64(65535, 0, 0, 32000)); set(color, 1, 0, QRgba64::fromRgba64(123, 456, 789, 0));
    for (const auto& mode : {QString("monochrome"), QString("sepia"), QString("posterize")}) {
        require(styleDisplayFrame(color, {mode, 4, .5}, &again, &error), error);
        const auto p = pixel(again, 0, 0); const std::array<double, 3> styled = mode == "monochrome" ? std::array<double, 3>{.2126, .2126, .2126}
            : mode == "sepia" ? std::array<double, 3>{.393, .349, .272} : std::array<double, 3>{1, 0, 0};
        require(std::abs(int(p.red()) - std::lround((1 + styled[0]) * .5 * 65535)) <= 1
            && std::abs(int(p.green()) - std::lround(styled[1] * .5 * 65535)) <= 1
            && std::abs(int(p.blue()) - std::lround(styled[2] * .5 * 65535)) <= 1 && p.alpha() == 32000
            && pixel(again, 1, 0) == pixel(color, 1, 0), "independent style formula/strength/alpha");
    }
    color.fill(QColor::fromRgba64(10000, 33000, 50000, 65535));
    require(styleDisplayFrame(color, {"posterize", 4, 1}, &again, &error)
        && pixel(again, 0, 0).red() == 0 && pixel(again, 0, 0).green() == 43690 && pixel(again, 0, 0).blue() == 43690, "posterize level count");
    std::cout << "PASS deterministic native-frame grain, independent distribution/channels, style matrices/strength/levels and alpha\n";
}
void guards()
{
    QString error; QImage input(3, 2, QImage::Format_RGBA64); input.fill(Qt::green);
    QImage output(2, 2, QImage::Format_RGBA64); output.fill(Qt::red); const auto unchanged = output;
    const double nan = std::numeric_limits<double>::quiet_NaN(); std::atomic_bool cancelled{true};
    require(!blurDisplayFrame(input, {129, 1}, &output, &error) && !blurDisplayFrame(input, {nan, 1}, &output, &error)
        && !sharpenDisplayFrame(input, {1, 5, 0, 1}, &output, &error)
        && !grainDisplayFrame(input, {.1, 0, 1, false, 0, 0}, &output, &error)
        && !styleDisplayFrame(input, {"unknown", 8, 1}, &output, &error) && output == unchanged, "invalid settings changed output");
    require(!blurDisplayFrame(input, {}, &output, &error, &cancelled) && !sharpenDisplayFrame(input, {}, &output, &error, &cancelled)
        && !grainDisplayFrame(input, {}, &output, &error, &cancelled) && !styleDisplayFrame(input, {}, &output, &error, &cancelled)
        && output == unchanged, "cancelled filters changed output");
    input.setColorSpace(QColorSpace::DisplayP3);
    require(!blurDisplayFrame(input, {}, &output, &error) && !sharpenDisplayFrame(input, {}, &output, &error)
        && !grainDisplayFrame(input, {}, &output, &error) && !styleDisplayFrame(input, {}, &output, &error) && output == unchanged, "unsupported color accepted");
    std::cout << "PASS invalid values/color and cancellation preserve receiver\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { blurAndSharpen(); grainAndStyles(); guards(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
