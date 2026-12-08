#include "../src/media/transitionframe.h"

#include <QColorSpace>
#include <cmath>
#include <iostream>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
QImage image(QRgba64 color, QSize size = {4, 4})
{
    QImage result(size, QImage::Format_RGBA64); result.fill(QColor::fromRgba64(color)); return result;
}
QRgba64 pixel(const QImage& value, int x = 0, int y = 0)
{ return reinterpret_cast<const QRgba64*>(value.constScanLine(y))[x]; }
void endpointsAndDissolve()
{
    const auto red = image(QRgba64::fromRgba64(65535, 0, 0, 65535));
    const auto blue = image(QRgba64::fromRgba64(0, 0, 65535, 65535));
    for (auto style : {VideoTransitionStyle::Dissolve, VideoTransitionStyle::FadeThroughBlack,
         VideoTransitionStyle::WipeLeft, VideoTransitionStyle::WipeRight, VideoTransitionStyle::WipeUp, VideoTransitionStyle::WipeDown}) {
        QImage out; QString error;
        require(mixTransitionFrames(red, blue, style, 0, 5, &out, &error) && out == red, "first frame changed");
        require(mixTransitionFrames(red, blue, style, 4, 5, &out, &error) && out == blue, "last frame changed");
        out.fill(Qt::green); require(pixel(blue).blue() == 65535 && pixel(blue).green() == 0, "writing result changed source");
    }
    QImage out; QString error;
    require(mixTransitionFrames(red, blue, VideoTransitionStyle::Dissolve, 2, 5, &out, &error), "dissolve failed");
    require(pixel(out) == QRgba64::fromRgba64(32768, 0, 32768, 65535), "16-bit middle lost precision");
    require(mixTransitionFrames(red, blue, VideoTransitionStyle::FadeThroughBlack, 2, 5, &out, &error)
        && pixel(out) == QRgba64::fromRgba64(0, 0, 0, 65535), "fade midpoint not opaque black");
    require(mixTransitionFrames(red, blue, VideoTransitionStyle::FadeThroughBlack, 1, 5, &out, &error)
        && pixel(out) == QRgba64::fromRgba64(32768, 0, 0, 65535), "fade-in-side sample changed");
    std::cout << "PASS exact endpoints, independent 16-bit dissolve/fade samples and source protection\n";
}
void alphaAndRange()
{
    const auto a = image(QRgba64::fromRgba64(57000, 12000, 2000, 12345));
    const auto b = image(QRgba64::fromRgba64(1000, 60000, 30000, 45678));
    QString error; QImage out;
    for (int frame = 1; frame < 16; ++frame) {
        require(mixTransitionFrames(a, b, VideoTransitionStyle::Dissolve, frame, 17, &out, &error), "alpha mix failed");
        const double progress = frame / 16.0, alpha = 12345 * (1 - progress) + 45678 * progress;
        const auto actual = pixel(out);
        require(actual.alpha() == std::lround(alpha), "alpha not linearly mixed");
        for (int channel = 0; channel < 3; ++channel) {
            const int from[] = {57000, 12000, 2000}, to[] = {1000, 60000, 30000};
            const quint16 got[] = {actual.red(), actual.green(), actual.blue()};
            require(got[channel] == std::lround((from[channel] * 12345.0 * (1 - progress) + to[channel] * 45678.0 * progress) / alpha),
                "transparent pixel diverged from independent premultiplied oracle");
        }
    }
    const auto transparent = image(QRgba64::fromRgba64(65535, 0, 0, 0));
    const auto blue = image(QRgba64::fromRgba64(0, 0, 65535, 65535));
    require(mixTransitionFrames(transparent, blue, VideoTransitionStyle::Dissolve, 1, 3, &out, &error)
        && pixel(out) == QRgba64::fromRgba64(0, 0, 65535, 32768), "transparent red leaked into blue edge");
    const auto original = out;
    for (const auto invalid : {-1LL, 3LL}) require(!mixTransitionFrames(a, b, VideoTransitionStyle::Dissolve, invalid, 3, &out, &error) && out == original, "bad frame changed receiver");
    require(!mixTransitionFrames(a, b, VideoTransitionStyle::Dissolve, 0, 1, &out, &error) && out == original, "one-frame transition accepted");
    require(!mixTransitionFrames(a, b, VideoTransitionStyle(99), 1, 3, &out, &error) && out == original, "unknown transition accepted");
    require(!mixTransitionFrames(a, image({}, {3, 3}), VideoTransitionStyle::Dissolve, 1, 3, &out, &error) && out == original, "unequal sizes accepted");
    auto colored = a; colored.setColorSpace(QColorSpace::SRgb);
    require(!mixTransitionFrames(colored, b, VideoTransitionStyle::Dissolve, 1, 3, &out, &error) && out == original, "different color spaces mixed silently");
    require(mixTransitionFrames(a, b, VideoTransitionStyle::Dissolve, 86400LL * 120, 86400LL * 240, &out, &error), "largest valid transition failed");
    std::cout << "PASS independent premultiplied alpha oracle, transparent edges, maximum range and atomic invalid input\n";
}
void wipeDirections()
{
    const auto a = image(QRgba64::fromRgba64(65535, 0, 0, 65535)), b = image(QRgba64::fromRgba64(0, 0, 65535, 65535));
    QString error; QImage out;
    for (auto style : {VideoTransitionStyle::WipeLeft, VideoTransitionStyle::WipeRight, VideoTransitionStyle::WipeUp, VideoTransitionStyle::WipeDown}) {
        require(mixTransitionFrames(a, b, style, 2, 5, &out, &error), "wipe failed");
        for (int y = 0; y < 4; ++y) for (int x = 0; x < 4; ++x) {
            const bool incoming = style == VideoTransitionStyle::WipeLeft ? x >= 2 : style == VideoTransitionStyle::WipeRight ? x < 2
                : style == VideoTransitionStyle::WipeUp ? y >= 2 : y < 2;
            require(pixel(out, x, y) == pixel(incoming ? b : a), "wipe direction or boundary wrong");
        }
    }
    require(mixTransitionFrames(a, b, VideoTransitionStyle::WipeRight, 1, 9, &out, &error)
        && pixel(out, 0) == QRgba64::fromRgba64(32768, 0, 32768, 65535) && pixel(out, 1) == pixel(a), "wipe subpixel coverage wrong");
    std::cout << "PASS four independent wipe directions and fractional boundary coverage\n";
}
}
int main()
{
    try { endpointsAndDissolve(); alphaAndRange(); wipeDirections(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
