#include "../src/media/displayscopes.h"
#include "../src/media/colorgradeframe.h"
#include <QColorSpace>
#include <iostream>
#include <numeric>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const char* text) { if (!ok) throw std::runtime_error(text); }
void totals(const DisplayScopes& value)
{
    for (const auto& channel : value.histogram)
        require(std::accumulate(channel.cbegin(), channel.cend(), std::uint64_t{}) == value.pixels, "histogram lost or duplicated pixels");
    require(std::accumulate(value.waveform.cbegin(), value.waveform.cend(), std::uint64_t{}) == value.pixels, "waveform lost or duplicated pixels");
}
void primaries()
{
    QImage input(2, 2, QImage::Format_RGBA64); input.setColorSpace(QColorSpace::SRgb);
    auto* top = reinterpret_cast<QRgba64*>(input.scanLine(0)); auto* bottom = reinterpret_cast<QRgba64*>(input.scanLine(1));
    top[0] = QRgba64::fromRgba64(65535, 0, 0, 65535); top[1] = QRgba64::fromRgba64(0, 65535, 0, 65535);
    bottom[0] = QRgba64::fromRgba64(0, 0, 65535, 65535); bottom[1] = QRgba64::fromRgba64(65535, 65535, 65535, 65535);
    const auto original = input.copy(); DisplayScopes scopes; QString error;
    require(analyzeDisplayScopes(input, 256, &scopes, &error) && scopes.columns == 2 && scopes.pixels == 4, "small image or requested extent changed");
    totals(scopes);
    for (int c = 0; c < 3; ++c) require(scopes.histogram[c][0] == 2 && scopes.histogram[c][255] == 2, "primary RGB endpoints incorrect");
    for (int bin : {54, 183, 18, 255}) require(scopes.histogram[3][bin] == 1, "independent Rec709 display-luma bucket incorrect");
    require(scopes.waveform[54] == 1 && scopes.waveform[18] == 1 && scopes.waveform[256 + 183] == 1
        && scopes.waveform[256 + 255] == 1 && input == original, "waveform lost horizontal position or changed input");
    bottom = reinterpret_cast<QRgba64*>(input.scanLine(1));
    bottom[0] = QRgba64::fromRgba64(65535, 0, 0, 0); bottom[1] = QRgba64::fromRgba64(65535, 65535, 65535, 32768);
    require(analyzeDisplayScopes(input, 2, &scopes, &error) && scopes.histogram[3][0] == 1 && scopes.histogram[3][128] == 1,
        "transparent or half-alpha pixels did not match black-background display"); totals(scopes);
    std::cout << "PASS RGB/luma endpoints, independent primary buckets, horizontal waveform positions and visible alpha against black\n";
}
void rampAndGrade()
{
    QImage input(256, 1, QImage::Format_RGBA64); auto* row = reinterpret_cast<QRgba64*>(input.scanLine(0));
    for (int x = 0; x < 256; ++x) row[x] = QRgba64::fromRgba64(quint16(x * 257), quint16(x * 257), quint16(x * 257), 65535);
    DisplayScopes scopes; QString error;
    require(analyzeDisplayScopes(input, 64, &scopes, &error), "gray ramp failed"); totals(scopes);
    for (int x = 0; x < 256; ++x) {
        for (int c = 0; c < 4; ++c) require(scopes.histogram[c][x] == 1, "gray ramp histogram bucket");
        require(scopes.waveform[(x / 4) * 256 + x] == 1, "gray ramp waveform bins");
    }
    QImage gray(1, 1, QImage::Format_RGBA64); reinterpret_cast<QRgba64*>(gray.bits())[0] = QRgba64::fromRgba64(32768, 32768, 32768, 65535);
    ColorGradeSettings grade; grade.exposure = 1; QImage changed;
    require(gradeDisplayFrame(gray, grade, &changed, &error) && analyzeDisplayScopes(changed, 256, &scopes, &error), "graded frame analysis failed");
    // sRGB 50% 编码亮度增一档线性曝光后约为 68.6%，应进入第 175 桶。
    for (int c = 0; c < 4; ++c) require(scopes.histogram[c][175] == 1, "histogram did not reflect actual grade");
    require(scopes.waveform[175] == 1 && scopes.waveform[128] == 0, "waveform retained ungraded frame");
    std::cout << "PASS complete gray ramp, exact column aggregation and two analysis views respond to actual exposure change\n";
}
void invalid()
{
    QImage input(2, 2, QImage::Format_RGBA64); input.fill(Qt::white); QString error;
    DisplayScopes output; output.columns = -77; const auto sentinel = output;
    for (int columns : {0, -1, 513}) require(!analyzeDisplayScopes(input, columns, &output, &error) && output == sentinel, "bad extent changed output");
    auto p3 = input; p3.setColorSpace(QColorSpace::DisplayP3);
    require(!analyzeDisplayScopes(p3, 2, &output, &error) && output == sentinel, "unconverted color accepted");
    require(!analyzeDisplayScopes({}, 2, &output, &error) && output == sentinel, "empty frame accepted");
    require(!analyzeDisplayScopes(QImage(8193, 1, QImage::Format_RGBA64), 2, &output, &error) && output == sentinel, "unsupported extent accepted");
    std::atomic_bool cancelled{true};
    require(!analyzeDisplayScopes(input, 2, &output, &error, &cancelled) && output == sentinel, "cancel replaced output");
    std::cout << "PASS invalid frame/extent/color and cancellation preserve receiver\n";
}
}
int main()
{
    try { primaries(); rampAndGrade(); invalid(); return 0; }
    catch (const std::exception& failure) { std::cerr << failure.what() << '\n'; return 1; }
}
