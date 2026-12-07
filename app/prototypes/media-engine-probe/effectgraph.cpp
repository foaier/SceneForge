#include "effectgraph.h"
#include "probechecks.h"
#ifdef SCENEFORGE_PROBE_OPENCV
#include "motionanalysis.h"
#endif

#include <QDir>
#include <QFileInfo>

namespace sceneforge::probe {
namespace {

std::unique_ptr<Mlt::Producer> source(Mlt::Profile &settings, const QString &directory,
                                    const QString &name)
{
    const QString path = QDir(directory).filePath(name + ".mkv");
    require(QFileInfo(path).isFile(), "missing effect fixture: " + path.toStdString());
    auto result = std::make_unique<Mlt::Producer>(settings, "avformat", path.toUtf8().constData());
    require(result->is_valid() && result->get_length() == 31, "invalid effect source duration");
    result->set("audio_index", -1);
    return result;
}

void brightness(Mlt::Profile &settings, Mlt::Producer &producer, const char *level)
{
    Mlt::Filter filter(settings, "brightness");
    require(filter.is_valid(), "brightness unavailable");
    filter.set("level", level);
    filter.set("alpha", 1.0);
    filter.set_in_and_out(0, 30);
    require(producer.attach(filter) == 0, "brightness attach failed");
}

std::unique_ptr<Mlt::Producer> masked(Mlt::Profile &settings, const QString &directory,
                                    const QString &scenario)
{
    auto result = source(settings, directory, "picture");
    // 独立的全局调整始终保留；关闭局部效果必须与仅有此调整的画面一致。
    brightness(settings, *result, "0.8");
    if (scenario == "mask-baseline")
        return result;
    const bool disabled = scenario == "mask-disabled";
    const QString mask = QDir(directory).filePath(
        scenario == "mask-corrected" ? "mask-corrected.mkv" : "mask.mkv");
    require(QFileInfo(mask).isFile(), "mask source missing");
    Mlt::Filter start(settings, "mask_start");
    Mlt::Filter change(settings, "brightness");
    Mlt::Filter apply(settings, "mask_apply");
    require(start.is_valid() && change.is_valid() && apply.is_valid(), "mask services unavailable");
    start.set("filter", "shape");
    start.set("filter.resource", mask.toUtf8().constData());
    start.set("filter.use_mix", 0);
    start.set("filter.use_luminance", 0);
    start.set("filter.audio_match", 0);
    change.set("level", "0=0.25;30=0.75");
    change.set("alpha", 1.0);
    // 显式选择当前构建已验证的合成器，不依赖 mask_apply 的可选模块默认值。
    apply.set("transition", "affine");
    apply.set("transition.rect", "0 0 320 180 1");
    apply.set("transition.distort", 1);
    apply.set("mlt_image_format", "rgba");
    for (Mlt::Filter *filter : {&start, &change, &apply}) {
        filter->set_in_and_out(0, 30);
        filter->set("disable", disabled ? 1 : 0);
        require(result->attach(*filter) == 0, "mask filter attach failed");
    }
    return result;
}

std::unique_ptr<Mlt::Producer> motion(Mlt::Profile &settings, const QString &directory,
                                    const QString &scenario)
{
    auto base = source(settings, directory, "picture");
    if (scenario == "motion-disabled")
        return base;
    auto title = source(settings, directory, "title");
    auto result = std::make_unique<Mlt::Tractor>(settings);
    require(result->set_track(*base, 0) == 0 && result->set_track(*title, 1) == 0,
            "motion graph tracks failed");
    Mlt::Transition transform(settings, "affine");
    require(transform.is_valid(), "affine unavailable");
    transform.set_in_and_out(0, 30);
    transform.set("distort", 1);
    transform.set("rect", scenario == "motion-step"
        ? "0|=0 0 320 180 1;30|=60 30 160 90 0.5"
        : "0=0 0 320 180 1;30=60 30 160 90 0.5");
    // 此版本 affine 的平面旋转名为 fix_rotate_x；不能按空间轴名称推断接口语义。
    transform.set("fix_rotate_x", scenario == "motion-rotate" ? "0=0;30=90" : "0");
    transform.set("always_active", 1);
    result->plant_transition(transform, 0, 1);
    return result;
}

std::unique_ptr<Mlt::Producer> stabilization(Mlt::Profile &settings, const QString &directory,
                                           const QString &scenario)
{
    auto result = source(settings, directory, "shake");
    if (scenario == "stabilize-baseline")
        return result;
    Mlt::Filter filter(settings, "avfilter.deshake");
    require(filter.is_valid(), "avfilter.deshake is unavailable in this build");
    filter.set_in_and_out(0, 30);
    filter.set("av.rx", 16);
    filter.set("av.ry", 16);
    filter.set("av.edge", 0);
    filter.set("av.blocksize", 8);
    filter.set("av.contrast", 20);
    filter.set("av.search", 0);
    filter.set("disable", scenario == "stabilize-disabled" ? 1 : 0);
    require(result->attach(filter) == 0, "stabilization attach failed");
    return result;
}

} // 匿名命名空间

std::unique_ptr<Mlt::Producer> effectGraph(Mlt::Profile &settings, const QString &directory,
                                         const QString &scenario)
{
#ifdef SCENEFORGE_PROBE_OPENCV
    if (scenario.startsWith("tracking-") || scenario.startsWith("stabilize-analysis-"))
        return analyzedMotionGraph(settings, directory, scenario);
#endif
    if (scenario.startsWith("mask-"))
        return masked(settings, directory, scenario);
    if (scenario.startsWith("motion-"))
        return motion(settings, directory, scenario);
    if (scenario.startsWith("stabilize-"))
        return stabilization(settings, directory, scenario);
    throw std::runtime_error("unknown effect scenario");
}

} // 命名空间 sceneforge::probe
