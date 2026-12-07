#include "rawdecodechecks.h"
#include "gespreview.h"
#include <gst/video/video.h>
#include <fstream>
#include <iostream>

namespace sceneforge::gesprobe {
namespace {
struct StopPipeline {
    void operator()(GstElement *pipeline) const {
        if (!pipeline) return;
        gst_element_set_state(pipeline, GST_STATE_NULL);
        gst_object_unref(pipeline);
    }
};
} // 匿名命名空间

void checkRawDecode(const std::string &fixtures, bool h264)
{
    // 独立顺序解码不经过 GES 合成器，用于区分源采样与后续颜色转换的差异。
    for (int source = 0; source < 2; ++source) {
        GError *error = nullptr;
        std::unique_ptr<GstElement, StopPipeline> pipeline(gst_parse_launch(
            "uridecodebin name=decode ! videoconvert ! video/x-raw,format=I420 "
            "! appsink name=out sync=false max-buffers=2 drop=false", &error));
        const std::string detail = error ? error->message : "unknown graph error";
        const bool failed = error != nullptr;
        g_clear_error(&error);
        require(pipeline && !failed, "raw decoder graph failed: " + detail);
        std::unique_ptr<GstElement, ObjectRelease> decoder(gst_bin_get_by_name(GST_BIN(pipeline.get()), "decode"));
        std::unique_ptr<GstElement, ObjectRelease> sink(gst_bin_get_by_name(GST_BIN(pipeline.get()), "out"));
        require(decoder && sink, "raw decoder source/sink missing");
        const std::string suffix = h264 ? "mp4" : "mkv";
        const auto uri = fileUri(fixtures + "/素材 " + std::to_string(source) + "." + suffix);
        g_object_set(decoder.get(), "uri", uri.c_str(), nullptr);
        std::ifstream reference(fixtures + "/decoder-yuv-" + suffix + "-" + std::to_string(source) + ".reference");
        require(reference.good(), "independent raw decoder reference missing");
        require(gst_element_set_state(pipeline.get(), GST_STATE_PLAYING) != GST_STATE_CHANGE_FAILURE,
                "raw decoder did not start");
        std::array<int, 3> expected{};
        for (int frame = 0; frame < 75; ++frame) {
            require(bool(reference >> expected[0] >> expected[1] >> expected[2]), "raw reference truncated");
            std::unique_ptr<GstSample, decltype(&gst_sample_unref)> sample(
                gst_app_sink_try_pull_sample(GST_APP_SINK(sink.get()), 5 * GST_SECOND), gst_sample_unref);
            require(sample != nullptr, "raw decoder sample missing");
            GstVideoInfo info;
            gst_video_info_init(&info);
            require(gst_video_info_from_caps(&info, gst_sample_get_caps(sample.get()))
                        && GST_VIDEO_INFO_FORMAT(&info) == GST_VIDEO_FORMAT_I420
                        && GST_VIDEO_INFO_WIDTH(&info) == 640 && GST_VIDEO_INFO_HEIGHT(&info) == 360,
                    "raw decoder changed the negotiated sample format");
            auto *buffer = gst_sample_get_buffer(sample.get());
            require(buffer && GST_BUFFER_PTS(buffer) == static_cast<GstClockTime>(frame) * GST_SECOND / 25,
                    "raw decoder presentation order changed");
            GstVideoFrame mapped{};
            require(gst_video_frame_map(&mapped, &info, buffer, GST_MAP_READ), "raw sample mapping failed");
            std::array<int, 3> actual{};
            for (int plane = 0; plane < 3; ++plane) {
                const int row = plane == 0 ? 180 : 90;
                const int column = plane == 0 ? 320 : 160;
                const auto *bytes = static_cast<const unsigned char *>(GST_VIDEO_FRAME_PLANE_DATA(&mapped, plane));
                actual[plane] = bytes[row * GST_VIDEO_FRAME_PLANE_STRIDE(&mapped, plane) + column];
            }
            gst_video_frame_unmap(&mapped);
            if (frame == 0) {
                for (const auto &element : elementInventory(pipeline.get())) std::cout << "ELEMENT " << element << '\n';
                std::cout << "RAW_COLOR range=" << info.colorimetry.range << " matrix=" << info.colorimetry.matrix
                          << " transfer=" << info.colorimetry.transfer << " primaries=" << info.colorimetry.primaries << std::endl;
            }
            for (int plane = 0; plane < 3; ++plane)
                require(actual[plane] == expected[plane], "raw source sample mismatch file=" + std::to_string(source)
                    + " frame=" + std::to_string(frame) + " plane=" + std::to_string(plane)
                    + " expected=" + std::to_string(expected[plane]) + " actual=" + std::to_string(actual[plane]));
        }
        std::unique_ptr<GstSample, decltype(&gst_sample_unref)> extra(
            gst_app_sink_try_pull_sample(GST_APP_SINK(sink.get()), 5 * GST_SECOND), gst_sample_unref);
        require(!extra && gst_app_sink_is_eos(GST_APP_SINK(sink.get())), "raw decoder did not end after 75 frames");
        require(!(reference >> expected[0]), "raw reference has extra data");
    }
    std::cout << "PASS raw " << (h264 ? "H264" : "FFV1") << " two sources: 150 exact YUV samples/timestamps\n";
}

} // 命名空间 sceneforge::gesprobe
