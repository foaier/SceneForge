#include "probechecks.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <random>
#include <vector>

namespace sceneforge::probe {
namespace {

std::array<int, 4> rgba(Mlt::Producer &producer, int position)
{
    auto frame = frameAt(producer, position);
    int width = 640;
    int height = 360;
    auto format = mlt_image_rgba;
    const auto *image = frame->get_image(format, width, height);
    require(image && format == mlt_image_rgba && width == 640 && height == 360,
            "RGBA frame format/dimensions changed");
    const int offset = (height / 2 * width + width / 2) * 4;
    return {image[offset], image[offset + 1], image[offset + 2], image[offset + 3]};
}

} // 匿名命名空间

void checkSequence()
{
    auto settings = profile();
    Mlt::Producer red(settings, "colour", "#ff0000");
    Mlt::Producer green(settings, "colour", "#00ff00");
    Mlt::Producer blue(settings, "colour", "#0000ff");
    require(red.is_valid() && green.is_valid() && blue.is_valid(), "colour service missing");
    Mlt::Playlist sequence(settings);
    require(sequence.append(red, 3, 14) == 0 && sequence.append(green, 5, 11) == 0
                && sequence.blank(4) == 0 && sequence.append(blue, 10, 20) == 0,
            "playlist construction failed");
    require(sequence.get_playtime() == 35 && sequence.count() == 4, "cut/gap duration mismatch");
    require(sequence.clip_start(1) == 12 && sequence.clip_start(3) == 24,
            "clip boundary mismatch");
    // 播放列表的空白帧没有像素源；显式底轨决定空白显示，避免落到默认测试图。
    Mlt::Producer background(settings, "colour", "#000000");
    background.set_in_and_out(0, 34);
    Mlt::Tractor graph(settings);
    require(graph.set_track(background, 0) == 0 && graph.set_track(sequence, 1) == 0,
            "sequence graph construction failed");
    std::vector<int> positions;
    for (int repeat = 0; repeat < 8; ++repeat)
        for (int frame = 0; frame < 35; ++frame)
            positions.push_back(frame);
    std::mt19937 random(5006);
    std::shuffle(positions.begin(), positions.end(), random);
    for (const int position : positions) {
        const auto image = rgba(graph, position);
        const std::array<int, 3> expected = position < 12 ? std::array{255, 0, 0}
            : position < 19 ? std::array{0, 255, 0}
            : position < 24 ? std::array{0, 0, 0} : std::array{0, 0, 255};
        for (int channel = 0; channel < 3; ++channel)
            require(std::abs(image[channel] - expected[channel]) <= 1,
                    "wrong image after random seek at frame " + std::to_string(position)
                        + " channel=" + std::to_string(channel) + " value=" + std::to_string(image[channel]));
    }
    std::cout << "35 frames, three trimmed sources, five-frame gap, 280 shuffled pixel checks\n";
}

void checkComposite()
{
    auto settings = profile();
    Mlt::Tractor graph(settings);
    Mlt::Producer background(settings, "colour", "#000000");
    require(graph.set_track(background, 0) == 0, "background track failed");
    const std::array<const char *, 4> colors{"#ff0000", "#00ff00", "#0000ff", "#ffffff"};
    const std::array<const char *, 4> rectangles{
        "0/0:320x180:100", "320/0:320x180:100", "0/180:320x180:100", "320/180:320x180:100"};
    for (int track = 0; track < 4; ++track) {
        Mlt::Producer source(settings, "colour", colors[track]);
        source.set("hide", 2);
        require(source.is_valid() && graph.set_track(source, track + 1) == 0, "colour track failed");
        // core 的 composite 已被上游弃用；这里只验证图组合，不作为产品选型。
        Mlt::Transition composite(settings, "composite");
        require(composite.is_valid(), "composite service missing");
        composite.set("geometry", rectangles[track]);
        composite.set("distort", 1);
        composite.set("progressive", 1);
        composite.set("always_active", 1);
        graph.plant_transition(composite, 0, track + 1);
    }
    // 核心颜色源的 YUV422 明确使用 BT.601 数值，不能据 profile 的 709 字段声称色彩管理通过。
    const std::array<std::array<int, 3>, 4> expected{{{81, 90, 240}, {145, 54, 34},
                                                   {41, 240, 110}, {235, 128, 128}}};
    for (const int position : {0, 24, 3, 49, 1}) {
        auto frame = frameAt(graph, position);
        int width = 640;
        int height = 360;
        auto format = mlt_image_yuv422;
        const auto *image = frame->get_image(format, width, height);
        require(image && format == mlt_image_yuv422 && width == 640 && height == 360,
                "four-track output format changed");
        for (int quadrant = 0; quadrant < 4; ++quadrant) {
            const int x = (quadrant % 2) * 320 + 160;
            const int y = (quadrant / 2) * 180 + 90;
            const auto *pixel = image + (y * width + x) * 2;
            const std::array<int, 3> actual{pixel[0], pixel[1], pixel[3]};
            for (int channel = 0; channel < 3; ++channel)
                require(std::abs(actual[channel] - expected[quadrant][channel]) <= 2,
                        "four-track pixel mismatch quadrant=" + std::to_string(quadrant)
                            + " channel=" + std::to_string(channel) + " value=" + std::to_string(actual[channel]));
        }
    }
    std::cout << "four synthetic picture tracks composited, 20 quadrant pixel checks; NOT four video decoders\n";
}

void checkKeyframes()
{
    auto settings = profile();
    Mlt::Producer white(settings, "colour", "#ffffff");
    Mlt::Filter brightness(settings, "brightness");
    require(brightness.is_valid(), "brightness service missing");
    brightness.set("level", "0=0;10=1");
    brightness.set("alpha", 1.0);
    brightness.set_in_and_out(0, 10);
    require(white.attach(brightness) == 0, "brightness attach failed");
    for (const int position : {10, 0, 5, 2, 8, 0, 10}) {
        const auto image = rgba(white, position);
        for (int channel = 0; channel < 3; ++channel)
            require(std::abs(image[channel] - position * 25.5) <= 1.1,
                    "keyframe interpolation pixel mismatch at frame " + std::to_string(position));
    }
    std::cout << "actual brightness pixels at seven shuffled linear-keyframe positions\n";
}

} // 命名空间 sceneforge::probe
