#include "gespreview.h"
#include "picturechecks.h"
#include "rawdecodechecks.h"
#include "timelineyuvchecks.h"
#include <algorithm>
#include <fstream>
#include <iostream>
#include <random>
#include <vector>

namespace {
std::vector<std::array<int, 4>> reference(const std::string &root, int source, bool h264)
{
    std::ifstream input(root + "/rgba-accurate-" + (h264 ? "mp4-" : "mkv-") + std::to_string(source) + ".reference");
    std::vector<std::array<int, 4>> result;
    std::array<int, 4> color{};
    while (input >> color[0] >> color[1] >> color[2] >> color[3]) result.push_back(color);
    sceneforge::gesprobe::require(result.size() == 75, "independent FFmpeg RGBA reference unavailable");
    return result;
}
}

int main(int argc, char **argv)
{
    using namespace sceneforge::gesprobe;
    gst_init(&argc, &argv);
    if (!ges_init()) return 2;
    int code = 0;
    try {
        require(argc == 3, "usage: SceneForgeGesProbe ffv1|h264|ffv1_markers|h264_markers fixture-directory");
        const std::string scenario = argv[1];
        require(scenario == "ffv1" || scenario == "h264" || scenario == "ffv1_markers" || scenario == "h264_markers"
                    || scenario == "lifecycle" || scenario == "raw_ffv1" || scenario == "raw_h264"
                    || scenario == "timeline_yuv_ffv1" || scenario == "timeline_yuv_h264",
                "unknown GES scenario");
        if (scenario == "lifecycle") {
            checkLifecycle(argv[2]);
            ges_deinit();
            gst_deinit();
            return 0;
        }
        if (scenario == "raw_ffv1" || scenario == "raw_h264") {
            checkRawDecode(argv[2], scenario == "raw_h264");
            ges_deinit();
            gst_deinit();
            return 0;
        }
        if (scenario.starts_with("timeline_yuv_")) {
            checkTimelineYuv(argv[2], scenario == "timeline_yuv_h264");
            ges_deinit();
            gst_deinit();
            return 0;
        }
        const bool h264 = scenario.starts_with("h264");
        const bool markers = scenario.ends_with("_markers");
        const std::string root = argv[2];
        const auto first = reference(root, 0, h264);
        const auto second = reference(root, 1, h264);
        const auto suffix = h264 ? ".mp4" : ".mkv";
        const std::string basename = markers ? "/定位标记 " : "/素材 ";
        Preview preview(fileUri(root + basename + "0" + suffix), fileUri(root + basename + "1" + suffix));
        require(preview.duration() == 40 * GST_SECOND / 25, "GES sequence duration changed");
        std::vector<int> positions;
        for (int repeat = 0; repeat < 3; ++repeat)
            for (int frame = 0; frame < 40; ++frame) positions.push_back(frame);
        std::mt19937 random(506);
        std::shuffle(positions.begin(), positions.end(), random);
        std::set<std::string> seenElements;
        for (const int position : positions) {
            const auto picture = preview.frame(position);
            if (seenElements.empty()) preview.dumpGraph(scenario);
            for (const auto &element : preview.elements())
                if (seenElements.insert(element).second) std::cout << "ELEMENT " << element << std::endl;
            const auto expected = position < 20 ? first[10 + position]
                : position < 25 ? std::array<int, 4>{0, 0, 0, 255} : second[20 + position - 25];
            require(picture.streamTime == static_cast<GstClockTime>(position) * GST_SECOND / 25,
                    "GES presentation time mismatch at=" + std::to_string(position)
                        + " actual=" + std::to_string(picture.streamTime));
            if (markers) {
                checkMarkerPicture(picture, position);
                continue;
            }
            for (int channel = 0; channel < 4; ++channel)
                require(std::abs(picture.rgba[channel] - expected[channel]) <= (channel == 3 ? 0 : 1),
                        "GES decoded reference mismatch at=" + std::to_string(position)
                            + " channel=" + std::to_string(channel) + " expected=" + std::to_string(expected[channel])
                            + " actual=" + std::to_string(picture.rgba[channel]));
        }
        std::cout << "PASS GES actual " << (h264 ? "H264" : "FFV1")
                  << " clips: two trims, five-frame gap, 120 shuffled "
                  << (markers ? "exact frame identity/timestamp checks (not color fidelity)" : "RGBA/timestamp checks") << '\n';
    } catch (const std::exception &error) {
        std::cerr << "FAIL GES: " << error.what() << '\n';
        code = 1;
    }
    ges_deinit();
    gst_deinit();
    return code;
}
