#include "picturechecks.h"
#include <iostream>
#include <stdexcept>

namespace sceneforge::gesprobe {

void checkMarkerPicture(const Picture &picture, int position)
{
    require(picture.streamTime == static_cast<GstClockTime>(position) * GST_SECOND / 25,
            "GES marker timestamp mismatch at=" + std::to_string(position));
    // 大幅灰阶编码用于精确识别帧号；宽间隔判断不作为色彩数值验收。
    const int identity = position < 20 ? 10 + position : 128 + 20 + position - 25;
    for (int bar = 0; bar < 8; ++bar) {
        const auto pixel = picture.markers[bar];
        require(pixel[3] == 255, "GES marker alpha is not opaque");
        for (int channel = 0; channel < 3; ++channel) {
            const bool gap = position >= 20 && position < 25;
            const bool high = ((identity >> bar) & 1) != 0;
            // 空白沿用独立 RGBA 检查的 ±1 舍入范围，仍须与最低标记亮度清楚区分。
            require(gap ? pixel[channel] <= 1 : high ? pixel[channel] > 160 : pixel[channel] < 64,
                "GES marker mismatch at=" + std::to_string(position) + " bit=" + std::to_string(bar)
                    + " channel=" + std::to_string(channel) + " value=" + std::to_string(pixel[channel]));
        }
    }
}

void checkLifecycle(const std::string &fixtures)
{
    const auto first = fileUri(fixtures + "/定位标记 0.mkv");
    const auto second = fileUri(fixtures + "/定位标记 1.mkv");
    gchar *id = g_uuid_string_random();
    const auto missing = fileUri(fixtures + "/missing-ges-" + id + ".mkv");
    g_free(id);
    bool rejected = false;
    try {
        Preview invalid(first, missing);
    } catch (const std::runtime_error &error) {
        rejected = std::string(error.what()).starts_with("GES actual file discovery failed:");
    }
    require(rejected, "GES missing input must fail without a usable sequence");
    for (int session = 0; session < 3; ++session) {
        Preview preview(first, second);
        for (const int invalid : {-1, 40}) {
            rejected = false;
            try { preview.frame(invalid); }
            catch (const std::runtime_error &error) {
                rejected = std::string(error.what()) == "GES requested frame outside test sequence";
            }
            require(rejected, "GES invalid position was accepted");
        }
        for (const int position : {39, 0, 25, 19, 20, 24}) checkMarkerPicture(preview.frame(position), position);
        // 每次离开作用域先停止并释放整张图，下一次不能沿用前次预卷画面。
    }
    std::cout << "PASS GES missing-source failure, three replacement sessions and exact boundary frames\n";
}

} // 命名空间 sceneforge::gesprobe
