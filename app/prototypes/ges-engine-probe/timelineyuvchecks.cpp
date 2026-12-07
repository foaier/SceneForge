#include "timelineyuvchecks.h"
#include "gespreview.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <random>
#include <vector>

namespace sceneforge::gesprobe {

void checkTimelineYuv(const std::string &fixtures, bool h264)
{
    // 绕过 RGB 显示转换，独立检查 GES 实际裁剪/合成有没有改变源采样。
    const std::string suffix = h264 ? "mp4" : "mkv";
    std::array<std::array<std::array<int, 3>, 75>, 2> reference{};
    for (int source = 0; source < 2; ++source) {
        std::ifstream input(fixtures + "/decoder-yuv-" + suffix + "-" + std::to_string(source) + ".reference");
        for (auto &pixel : reference[source])
            require(bool(input >> pixel[0] >> pixel[1] >> pixel[2]), "timeline YUV reference missing or truncated");
        int extra = 0;
        require(!(input >> extra), "timeline YUV reference has extra data");
    }
    Preview preview(fileUri(fixtures + "/素材 0." + suffix), fileUri(fixtures + "/素材 1." + suffix), true);
    require(preview.duration() == 40 * GST_SECOND / 25, "YUV sequence duration changed");
    std::vector<int> positions;
    for (int repeat = 0; repeat < 3; ++repeat)
        for (int frame = 0; frame < 40; ++frame) positions.push_back(frame);
    std::mt19937 random(506);
    std::shuffle(positions.begin(), positions.end(), random);
    bool inspected = false;
    for (const int position : positions) {
        const auto picture = preview.frame(position);
        if (!inspected) {
            preview.dumpGraph(h264 ? "timeline-yuv-h264" : "timeline-yuv-ffv1");
            for (const auto &element : preview.elements()) std::cout << "ELEMENT " << element << '\n';
            inspected = true;
        }
        const auto expected = position < 20 ? reference[0][position + 10]
            : position < 25 ? std::array<int, 3>{16, 128, 128} : reference[1][position - 25 + 20];
        require(picture.streamTime == static_cast<GstClockTime>(position) * GST_SECOND / 25,
                "YUV sequence timestamp mismatch");
        for (int plane = 0; plane < 3; ++plane)
            require(picture.yuv[plane] == expected[plane],
                    "GES timeline YUV changed at=" + std::to_string(position) + " plane=" + std::to_string(plane)
                        + " expected=" + std::to_string(expected[plane]) + " actual=" + std::to_string(picture.yuv[plane]));
    }
    std::cout << "PASS GES " << suffix << " timeline: 120 shuffled YUV samples/timestamps, exact trim/gap/source identity\n";
}

} // 命名空间 sceneforge::gesprobe
