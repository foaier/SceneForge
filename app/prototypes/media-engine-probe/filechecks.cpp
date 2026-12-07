#include "probechecks.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <iostream>
#include <fstream>
#include <random>
#include <string>
#include <vector>

namespace sceneforge::probe {
namespace {

std::string fixturePath(int index, bool h264)
{
    return "fixtures/素材 " + std::to_string(index) + (h264 ? ".mp4" : ".mkv");
}

std::vector<int> decodedLumaReference(int index, bool h264)
{
    std::vector<int> result;
    if (h264) {
        // 文件名含中文，MinGW 的窄文件接口不保证 UTF-8；参考表使用单独的 ASCII 文件名。
        std::ifstream input("fixtures/h264-" + std::to_string(index) + ".reference");
        int y = 0;
        int u = 0;
        int v = 0;
        while (input >> y >> u >> v) {
            require(std::abs(u - 128) <= 1 && std::abs(v - 128) <= 1, "reference chroma mismatch");
            result.push_back(y);
        }
        require(input.eof() && result.size() == 75, "independent decoded reference missing");
    } else {
        for (int frame = 0; frame < 75; ++frame)
            result.push_back(32 + index * 32 + frame);
    }
    return result;
}

std::vector<std::array<int, 4>> decodedRgbaReference(int index, bool h264)
{
    std::ifstream input("fixtures/rgba-accurate-" + std::string(h264 ? "mp4" : "mkv")
                        + "-" + std::to_string(index) + ".reference");
    std::vector<std::array<int, 4>> result;
    std::array<int, 4> pixel{};
    while (input >> pixel[0] >> pixel[1] >> pixel[2] >> pixel[3]) result.push_back(pixel);
    require(input.eof() && result.size() == 75, "independent RGBA reference missing");
    return result;
}

void checkPicture(Mlt::Producer &producer, int position, const std::vector<int> &levels,
                  const std::vector<std::array<int, 4>> &rgbaLevels = {})
{
    const bool rgba = !rgbaLevels.empty();
    auto frame = frameAt(producer, position);
    auto format = rgba ? mlt_image_rgba : mlt_image_yuv422;
    int width = 640;
    int height = 360;
    const auto *image = frame->get_image(format, width, height);
    require(image && format == (rgba ? mlt_image_rgba : mlt_image_yuv422) && width == 640 && height == 360,
            "decoded frame format changed");
    for (std::size_t quadrant = 0; quadrant < levels.size(); ++quadrant) {
        const int x = static_cast<int>(quadrant % 2) * 320 + 160;
        const int y = static_cast<int>(quadrant / 2) * 180 + 90;
        const auto *pixel = image + (y * width + x) * (rgba ? 4 : 2);
        if (rgba) {
            // affine 的输出是 RGBA，以独立解码结果核对，不假定解码/色彩舍入可由灰度公式代替。
            const auto expected = rgbaLevels[quadrant];
            require(std::abs(pixel[0] - expected[0]) <= 1 && std::abs(pixel[1] - expected[1]) <= 1
                        && std::abs(pixel[2] - expected[2]) <= 1 && pixel[3] == expected[3],
                    "affine decoded pixel mismatch at=" + std::to_string(position)
                        + " quadrant=" + std::to_string(quadrant) + " expected=" + std::to_string(expected[0])
                        + "," + std::to_string(expected[1]) + "," + std::to_string(expected[2])
                        + " actual=" + std::to_string(pixel[0]) + "," + std::to_string(pixel[1])
                        + "," + std::to_string(pixel[2]) + " alpha=" + std::to_string(pixel[3]));
            continue;
        }
        require(std::abs(pixel[0] - levels[quadrant]) <= 1
                    && std::abs(pixel[1] - 128) <= 1 && std::abs(pixel[3] - 128) <= 1,
                "decoded source/frame mismatch at timeline=" + std::to_string(position)
                    + " quadrant=" + std::to_string(quadrant) + " expected_luma="
                    + std::to_string(levels[quadrant]) + " actual_luma=" + std::to_string(pixel[0]));
    }
}

} // 匿名命名空间

void checkFiles(bool h264)
{
    auto settings = profile();
    Mlt::Producer first(settings, "loader", fixturePath(0, h264).c_str());
    Mlt::Producer second(settings, "loader", fixturePath(1, h264).c_str());
    require(first.is_valid() && second.is_valid(), "actual video files could not be opened");
    require(first.get_length() == 75 && second.get_length() == 75, "decoded media length mismatch");
    first.set("audio_index", -1);
    second.set("audio_index", -1);
    Mlt::Playlist sequence(settings);
    require(sequence.append(first, 10, 29) == 0 && sequence.blank(4) == 0
                && sequence.append(second, 20, 34) == 0, "actual-file playlist failed");
    Mlt::Producer background(settings, "colour", "#000000");
    background.set_in_and_out(0, 39);
    Mlt::Tractor graph(settings);
    require(graph.set_track(background, 0) == 0 && graph.set_track(sequence, 1) == 0,
            "actual-file graph failed");
    std::vector<int> positions;
    for (int repeat = 0; repeat < 3; ++repeat)
        for (int position = 0; position < 40; ++position)
            positions.push_back(position);
    std::mt19937 random(506);
    std::shuffle(positions.begin(), positions.end(), random);
    const auto firstReference = decodedLumaReference(0, h264);
    const auto secondReference = decodedLumaReference(1, h264);
    for (const int position : positions) {
        const int expected = position < 20 ? firstReference[10 + position]
            : position < 25 ? 16 : secondReference[20 + position - 25];
        checkPicture(graph, position, {expected});
    }
    std::cout << "two real " << (h264 ? "H264" : "FFV1")
              << " files with Chinese/space paths; trims+gap; 120 shuffled decoded-frame checks\n";
}

void checkFileComposite(bool h264, bool affine)
{
    auto settings = profile();
    Mlt::Tractor graph(settings);
    Mlt::Producer background(settings, "colour", "#000000");
    require(graph.set_track(background, 0) == 0, "file composite background failed");
    const std::array<const char *, 4> rectangles{
        "0/0:320x180:100", "320/0:320x180:100", "0/180:320x180:100", "320/180:320x180:100"};
    for (int track = 0; track < 4; ++track) {
        Mlt::Producer source(settings, "loader", fixturePath(track, h264).c_str());
        require(source.is_valid() && source.get_length() == 75, "video source missing or wrong duration");
        source.set("audio_index", -1);
        require(graph.set_track(source, track + 1) == 0, "actual file track failed");
        Mlt::Transition composite(settings, affine ? "affine" : "composite");
        require(composite.is_valid(), "file composite service missing");
        composite.set(affine ? "rect" : "geometry", rectangles[track]);
        composite.set("distort", 1);
        composite.set("progressive", 1);
        composite.set("always_active", 1);
        graph.plant_transition(composite, 0, track + 1);
    }
    const std::array references{decodedLumaReference(0, h264), decodedLumaReference(1, h264),
                                decodedLumaReference(2, h264), decodedLumaReference(3, h264)};
    const auto levels = [&references](int position) {
        return std::vector<int>{references[0][position], references[1][position],
                                references[2][position], references[3][position]};
    };
    std::array<std::vector<std::array<int, 4>>, 4> colors;
    if (affine)
        for (int index = 0; index < 4; ++index) colors[index] = decodedRgbaReference(index, h264);
    const auto rgbaLevels = [&colors, affine](int position) {
        return affine ? std::vector<std::array<int, 4>>{colors[0][position], colors[1][position],
                                                       colors[2][position], colors[3][position]}
                      : std::vector<std::array<int, 4>>{};
    };
    const auto start = std::chrono::steady_clock::now();
    for (int position = 0; position < 75; ++position)
        checkPicture(graph, position, levels(position), rgbaLevels(position));
    const auto seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    for (const int position : {74, 0, 24, 49, 1, 73})
        checkPicture(graph, position, levels(position), rgbaLevels(position));
    std::cout << "four actual 640x360 " << (h264 ? "H264" : "FFV1")
              << (affine ? " affine" : " composite")
              << " decoders, 75 sequential + six shuffled positions; sequential_seconds="
              << seconds << " (offline pull, not device playback or full-HD performance)\n";
}

} // 命名空间 sceneforge::probe
