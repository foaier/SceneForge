#include "gespreview.h"
#include <gst/video/video.h>
#include <stdexcept>
#include <iostream>

namespace sceneforge::gesprobe {
namespace {
constexpr GstClockTime frameTime = GST_SECOND / 25;

template<typename T> T *own(T *object)
{
    require(object != nullptr, "GES object creation failed");
    if (g_object_is_floating(object)) g_object_ref_sink(object);
    return object;
}

void throwOnError(GstMessage *message, const std::string &context)
{
    if (GST_MESSAGE_TYPE(message) != GST_MESSAGE_ERROR) return;
    GError *error = nullptr;
    gchar *debug = nullptr;
    gst_message_parse_error(message, &error, &debug);
    std::string detail = error ? error->message : "unknown pipeline error";
    if (debug) detail += std::string("; ") + debug;
    g_clear_error(&error);
    g_free(debug);
    throw std::runtime_error(context + ": " + detail);
}

void appendFile(GESLayer *layer, const std::string &uri, int start, int in, int count)
{
    GError *error = nullptr;
    std::unique_ptr<GESUriClipAsset, ObjectRelease> asset(ges_uri_clip_asset_request_sync(uri.c_str(), &error));
    const std::string detail = error ? error->message : "no discoverer error";
    g_clear_error(&error);
    require(asset != nullptr, "GES actual file discovery failed: " + detail);
    require(ges_layer_add_asset(layer, GES_ASSET(asset.get()), start * frameTime, in * frameTime,
                               count * frameTime, GES_TRACK_TYPE_VIDEO) != nullptr,
            "GES actual file clip insertion failed");
}
} // 匿名命名空间

void require(bool condition, const std::string &message)
{
    if (!condition) throw std::runtime_error(message);
}

std::string fileUri(const std::string &path)
{
    gchar *absolute = g_canonicalize_filename(path.c_str(), nullptr);
    GError *error = nullptr;
    gchar *uri = g_filename_to_uri(absolute, nullptr, &error);
    g_free(absolute);
    std::string result = uri ? uri : "";
    const std::string detail = error ? error->message : "invalid path";
    g_clear_error(&error);
    g_free(uri);
    require(!result.empty(), "GES file URI failed: " + detail);
    return result;
}

Preview::Preview(const std::string &firstUri, const std::string &secondUri, bool rawYuv)
    : pipeline_(own(ges_pipeline_new())), timeline_(own(ges_timeline_new())),
      sink_(own(gst_element_factory_make("appsink", nullptr))), rawYuv_(rawYuv)
{
    std::unique_ptr<GstElement, ObjectRelease> unusedAudio(own(gst_element_factory_make("fakesink", nullptr)));
    ges_pipeline_preview_set_audio_sink(pipeline_.get(), unusedAudio.get());
    std::unique_ptr<GESTrack, ObjectRelease> track(own(GES_TRACK(ges_video_track_new())));
    const char *caps = rawYuv_
        ? "video/x-raw,format=I420,width=640,height=360,framerate=25/1,pixel-aspect-ratio=1/1"
        : "video/x-raw,format=RGBA,colorimetry=sRGB,width=640,height=360,framerate=25/1,pixel-aspect-ratio=1/1";
    GstCaps *restriction = gst_caps_from_string(caps);
    require(restriction != nullptr, "GES video restriction caps failed");
    ges_track_set_restriction_caps(track.get(), restriction);
    gst_caps_unref(restriction);
    require(ges_timeline_add_track(timeline_.get(), track.get()), "GES video track insertion failed");
    auto *layer = ges_timeline_append_layer(timeline_.get());
    require(layer != nullptr, "GES clip layer failed");
    appendFile(layer, firstUri, 0, 10, 20);
    appendFile(layer, secondUri, 25, 20, 15);
    require(ges_timeline_commit_sync(timeline_.get()), "GES timeline commit failed");
    require(ges_pipeline_set_timeline(pipeline_.get(), timeline_.get()), "GES pipeline rejected timeline");
    GstCaps *output = gst_caps_from_string(caps);
    gst_app_sink_set_caps(GST_APP_SINK(sink_.get()), output);
    gst_caps_unref(output);
    gst_app_sink_set_max_buffers(GST_APP_SINK(sink_.get()), 2);
    g_object_set(sink_.get(), "sync", FALSE, "drop", FALSE, nullptr);
    ges_pipeline_preview_set_video_sink(pipeline_.get(), sink_.get());
    require(ges_pipeline_set_mode(pipeline_.get(), GES_PIPELINE_MODE_PREVIEW_VIDEO), "GES preview mode failed");
    check(gst_element_set_state(GST_ELEMENT(pipeline_.get()), GST_STATE_PAUSED) != GST_STATE_CHANGE_FAILURE,
          "GES pause/preparation failed");
    check(gst_element_get_state(GST_ELEMENT(pipeline_.get()), nullptr, nullptr, 10 * GST_SECOND)
              == GST_STATE_CHANGE_SUCCESS, "GES preparation did not complete");
}

void Preview::check(bool condition, const std::string &context) const
{
    // 仅在失败时读取错误总线，避免成功分支的参数求值提前清走尚未处理的错误。
    if (!condition) throw std::runtime_error(failure(context));
}

std::string Preview::failure(const std::string &context) const
{
    GstBus *bus = gst_pipeline_get_bus(GST_PIPELINE(pipeline_.get()));
    GstMessage *message = gst_bus_pop_filtered(bus, GST_MESSAGE_ERROR);
    std::string detail;
    if (message) {
        GError *error = nullptr;
        gchar *debug = nullptr;
        gst_message_parse_error(message, &error, &debug);
        if (error) detail = error->message;
        if (debug) detail += std::string("; ") + debug;
        g_clear_error(&error);
        g_free(debug);
        gst_message_unref(message);
    }
    gst_object_unref(bus);
    return context + (detail.empty() ? "" : ": " + detail);
}

GstClockTime Preview::duration() const { return ges_timeline_get_duration(timeline_.get()); }

void Preview::dumpGraph(const std::string &name) const
{
    // 只有显式设置 GST_DEBUG_DUMP_DOT_DIR 时才生成原型协商格式的诊断图。
    gst_debug_bin_to_dot_file_with_ts(GST_BIN(pipeline_.get()), GST_DEBUG_GRAPH_SHOW_ALL, name.c_str());
}

Picture Preview::frame(int position)
{
    require(position >= 0 && position < 40, "GES requested frame outside test sequence");
    const auto target = position * frameTime;
    std::unique_ptr<GstBus, ObjectRelease> bus(gst_pipeline_get_bus(GST_PIPELINE(pipeline_.get())));
    // NLE 的定位会异步切换图；get_state 可能在切换开始前返回上次暂停状态。
    // 清理旧完成事件和旧预卷画面，等待本次异步完成后才取图。
    while (auto *previous = gst_bus_pop(bus.get())) {
        std::unique_ptr<GstMessage, decltype(&gst_message_unref)> owned(previous, gst_message_unref);
        throwOnError(previous, "GES error before seek");
    }
    if (auto *previous = gst_app_sink_try_pull_preroll(GST_APP_SINK(sink_.get()), 0)) gst_sample_unref(previous);
    const auto flags = static_cast<GstSeekFlags>(GST_SEEK_FLAG_FLUSH | GST_SEEK_FLAG_ACCURATE);
    check(gst_element_seek_simple(GST_ELEMENT(pipeline_.get()), GST_FORMAT_TIME, flags, target),
          "GES accurate seek rejected");
    std::unique_ptr<GstMessage, decltype(&gst_message_unref)> completed(
        gst_bus_timed_pop_filtered(bus.get(), 5 * GST_SECOND,
            static_cast<GstMessageType>(GST_MESSAGE_ASYNC_DONE | GST_MESSAGE_ERROR)), gst_message_unref);
    require(completed != nullptr, "GES seek did not report asynchronous completion");
    throwOnError(completed.get(), "GES seek failed");
    check(gst_element_get_state(GST_ELEMENT(pipeline_.get()), nullptr, nullptr, 5 * GST_SECOND)
              == GST_STATE_CHANGE_SUCCESS, "GES seek did not complete");
    std::unique_ptr<GstSample, decltype(&gst_sample_unref)> sample(
        gst_app_sink_try_pull_preroll(GST_APP_SINK(sink_.get()), 5 * GST_SECOND), gst_sample_unref);
    check(sample != nullptr, "GES seek produced no preroll picture");
    GstVideoInfo information;
    gst_video_info_init(&information);
    require(gst_video_info_from_caps(&information, gst_sample_get_caps(sample.get()))
                && GST_VIDEO_INFO_FORMAT(&information) == (rawYuv_ ? GST_VIDEO_FORMAT_I420 : GST_VIDEO_FORMAT_RGBA),
            "GES output differs from the requested sample format");
    auto *buffer = gst_sample_get_buffer(sample.get());
    require(buffer && GST_BUFFER_PTS_IS_VALID(buffer), "GES picture has no presentation timestamp");
    Picture result;
    result.width = GST_VIDEO_INFO_WIDTH(&information);
    result.height = GST_VIDEO_INFO_HEIGHT(&information);
    result.streamTime = gst_segment_to_stream_time(gst_sample_get_segment(sample.get()), GST_FORMAT_TIME,
                                                   GST_BUFFER_PTS(buffer));
    if (result.streamTime != target) {
        const auto *segment = gst_sample_get_segment(sample.get());
        std::cerr << "seek diagnostic target=" << target << " pts=" << GST_BUFFER_PTS(buffer)
                  << " segment_start=" << segment->start << " time=" << segment->time
                  << " position=" << segment->position << " stream_time=" << result.streamTime << '\n';
    }
    require(result.width == 640 && result.height == 360, "GES picture dimensions changed");
    GstVideoFrame mapped{};
    require(gst_video_frame_map(&mapped, &information, buffer, GST_MAP_READ), "GES picture mapping failed");
    if (rawYuv_) {
        for (int plane = 0; plane < 3; ++plane) {
            const int width = plane == 0 ? 640 : 320;
            const int row = plane == 0 ? 180 : 90;
            const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&mapped, plane);
            if (stride < width) {
                gst_video_frame_unmap(&mapped);
                throw std::runtime_error("GES YUV picture has unsupported stride");
            }
            const auto *bytes = static_cast<const unsigned char *>(GST_VIDEO_FRAME_PLANE_DATA(&mapped, plane));
            result.yuv[plane] = bytes[row * stride + width / 2];
        }
        gst_video_frame_unmap(&mapped);
        return result;
    }
    const int stride = GST_VIDEO_FRAME_PLANE_STRIDE(&mapped, 0);
    if (stride < 640 * 4) {
        gst_video_frame_unmap(&mapped);
        throw std::runtime_error("GES picture has unsupported stride");
    }
    const auto *bytes = static_cast<const unsigned char *>(GST_VIDEO_FRAME_PLANE_DATA(&mapped, 0));
    for (int channel = 0; channel < 4; ++channel) result.rgba[channel] = bytes[180 * stride + 320 * 4 + channel];
    for (int bar = 0; bar < 8; ++bar)
        for (int channel = 0; channel < 4; ++channel)
            result.markers[bar][channel] = bytes[180 * stride + (bar * 80 + 40) * 4 + channel];
    gst_video_frame_unmap(&mapped);
    return result;
}

std::set<std::string> Preview::elements() const
{
    return elementInventory(GST_ELEMENT(pipeline_.get()));
}

std::set<std::string> elementInventory(GstElement *pipeline)
{
    std::set<std::string> result;
    std::unique_ptr<GstIterator, decltype(&gst_iterator_free)> iterator(
        gst_bin_iterate_recurse(GST_BIN(pipeline)), gst_iterator_free);
    GValue current = G_VALUE_INIT;
    auto state = gst_iterator_next(iterator.get(), &current);
    while (state == GST_ITERATOR_OK) {
        auto *factory = gst_element_get_factory(GST_ELEMENT(g_value_get_object(&current)));
        if (factory) {
            std::unique_ptr<GstPlugin, ObjectRelease> plugin(gst_plugin_feature_get_plugin(GST_PLUGIN_FEATURE(factory)));
            const auto *name = gst_plugin_feature_get_plugin_name(GST_PLUGIN_FEATURE(factory));
            result.insert(std::string(GST_OBJECT_NAME(factory)) + " plugin=" + (name ? name : "unknown")
                + " version=" + (plugin ? gst_plugin_get_version(plugin.get()) : "unknown")
                + " license=" + (plugin ? gst_plugin_get_license(plugin.get()) : "unknown"));
        }
        g_value_reset(&current);
        state = gst_iterator_next(iterator.get(), &current);
    }
    if (G_IS_VALUE(&current)) g_value_unset(&current);
    require(state == GST_ITERATOR_DONE, "GES graph changed during paused element inventory");
    return result;
}

} // 命名空间 sceneforge::gesprobe
