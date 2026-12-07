#pragma once

#include <ges/ges.h>
#include <gst/app/gstappsink.h>
#include <array>
#include <memory>
#include <set>
#include <string>

namespace sceneforge::gesprobe {

struct ObjectRelease { void operator()(gpointer object) const { if (object) g_object_unref(object); } };
struct PipelineRelease {
    void operator()(GESPipeline *pipeline) const {
        if (!pipeline) return;
        gst_element_set_state(GST_ELEMENT(pipeline), GST_STATE_NULL);
        g_object_unref(pipeline);
    }
};

struct Picture {
    std::array<int, 4> rgba{};
    std::array<int, 3> yuv{};
    std::array<std::array<int, 4>, 8> markers{};
    GstClockTime streamTime = GST_CLOCK_TIME_NONE;
    int width = 0;
    int height = 0;
};

// GES 的最小只读文件序列原型；输出送应用取样端，不播放声音或创建桌面窗口。
class Preview final {
public:
    Preview(const std::string &firstUri, const std::string &secondUri, bool rawYuv = false);
    Picture frame(int position);
    GstClockTime duration() const;
    std::set<std::string> elements() const;
    void dumpGraph(const std::string &name) const;
private:
    std::string failure(const std::string &context) const;
    void check(bool condition, const std::string &context) const;
    std::unique_ptr<GESPipeline, PipelineRelease> pipeline_;
    std::unique_ptr<GESTimeline, ObjectRelease> timeline_;
    std::unique_ptr<GstElement, ObjectRelease> sink_;
    bool rawYuv_ = false;
};

std::string fileUri(const std::string &path);
void require(bool condition, const std::string &message);
std::set<std::string> elementInventory(GstElement *pipeline);

} // 命名空间 sceneforge::gesprobe
