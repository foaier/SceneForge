#include "probechecks.h"
#include <array>
#include <cmath>
#include <iostream>

namespace sceneforge::probe {
namespace {
int sample16(const unsigned char *bytes, int offset)
{
    return bytes[offset] | (int(bytes[offset + 1]) << 8);
}
} // 匿名命名空间

void checkColorInput(bool requireUnknownFidelity)
{
    constexpr std::array levels{64, 128, 256, 384, 512, 640, 768, 940};
    const std::array names{"sdr", "pq", "hlg", "unknown"};
    constexpr std::array transfers{1, 16, 18, 2};
    for (int type = 0; type < 4; ++type) {
        auto settings = profile();
        settings.set_colorspace(type == 1 || type == 2 ? 2020 : 709);
        const auto path = std::string("fixtures/color-tagged-") + names[type] + "-10bit.mkv";
        Mlt::Producer source(settings, "loader", path.c_str());
        require(source.is_valid() && source.get_length() == 1, "10-bit color source missing");
        source.set("audio_index", -1);
        auto raw = frameAt(source, 0);
        auto format = mlt_image_yuv420p10;
        int width = 640;
        int height = 360;
        const auto *pixels = raw->get_image(format, width, height);
        require(pixels && format == mlt_image_yuv420p10 && width == 640 && height == 360,
                "color source lost requested 10-bit format");
        for (int bar = 0; (type != 3 || requireUnknownFidelity) && bar < 8; ++bar) {
            const int x = bar * 80 + 40;
            require(sample16(pixels, (180 * width + x) * 2) == levels[bar]
                        && sample16(pixels, width * height * 2 + (90 * (width / 2) + x / 2) * 2) == 512
                        && sample16(pixels, width * height * 5 / 2 + (90 * (width / 2) + x / 2) * 2) == 512,
                    "10-bit source sample changed for " + std::string(names[type]) + " bar=" + std::to_string(bar)
                        + " expected_y=" + std::to_string(levels[bar])
                        + " actual_y=" + std::to_string(sample16(pixels, (180 * width + x) * 2)));
        }
        require(source.get_int("meta.media.color_trc") == transfers[type] && raw->get_int("color_trc") == transfers[type],
                "source transfer characteristic changed for " + std::string(names[type])
                    + " producer=" + std::to_string(source.get_int("meta.media.color_trc"))
                    + " frame=" + std::to_string(raw->get_int("color_trc")));
        // 只对已标明的 SDR 样例检查普通 RGBA 数值；HDR/未知标记不能据此宣称显示转换通过。
        if (type == 0) {
            auto display = frameAt(source, 0);
            format = mlt_image_rgba;
            pixels = display->get_image(format, width, height);
            require(pixels && format == mlt_image_rgba, "SDR RGBA conversion failed");
            for (int bar = 0; bar < 8; ++bar) {
                const auto *pixel = pixels + (180 * width + bar * 80 + 40) * 4;
                const int expected = static_cast<int>(std::lround((levels[bar] - 64) * 255.0 / 876));
                for (int channel = 0; channel < 3; ++channel)
                    require(std::abs(int(pixel[channel]) - expected) <= 1, "SDR limited-range grayscale conversion mismatch");
                require(pixel[3] == 255, "SDR alpha changed");
            }
        }
        if (type == 3) {
            // 未标明矩阵时，loader 会按默认矩阵归一化；不能把转换后的值当作原始码值证明。
            std::cout << "PASS unknown transfer retained=" << transfers[type]
                      << " inferred_matrix=" << source.get_int("meta.media.colorspace")
                      << " normalized_bar1_y=" << sample16(pixels, (180 * width + 120) * 2)
                      << " normalized_bar1_u=" << sample16(pixels, width * height * 2 + (90 * (width / 2) + 60) * 2)
                      << " (raw-code fidelity/display NOT asserted for unknown matrix)\n";
        } else {
            std::cout << "PASS color input=" << names[type] << " bit_depth=10 exact_gray_codes=8 transfer=" << transfers[type]
                      << (type == 0 ? " limited-range SDR RGBA checked" : " display conversion NOT checked") << '\n';
        }
    }
}

} // 命名空间 sceneforge::probe
