#include "quadprobevideo.h"
#include <array>

namespace sceneforge::probe {

namespace {
const ProxyCatalog& catalog(const PlaybackLayout& layout)
{
    require(layout.proxyCatalog != nullptr, "quad playback needs a verified persistent proxy catalog");
    return *layout.proxyCatalog;
}
}
QuadProbeVideo::QuadProbeVideo(const PlaybackLayout &layout, const std::atomic_bool* cancelled)
    : layout_(layout), media_(catalog(layout), layout.sourceSet == VideoSourceSet::QuadProxy, cancelled),
      settings_(profile(layout.rate, 1001)), graph_(settings_)
{
    require(layout.rate == 60000 && layout.sourceSet != VideoSourceSet::Single,
            "quad fixture only supports the declared 60000/1001 source set");
    Mlt::Producer background(settings_, "colour", "#000000");
    background.set_in_and_out(0, layout.end - 1);
    require(graph_.set_track(background, 0) == 0, "quad background failed");
    const std::array<const char *, 4> rectangles{
        "0/0:320x180:100", "320/0:320x180:100", "0/180:320x180:100", "320/180:320x180:100"};
    for (int track = 0; track < 4; ++track) {
        const auto path = media_.paths()[track].toUtf8().toStdString();
        Mlt::Producer source(settings_, "loader", path.c_str());
        require(source.is_valid() && source.get_length() == 90, "quad source missing or wrong duration: " + path);
        source.set("audio_index", -1);
        Mlt::Playlist sequence(settings_);
        for (int cycle = 0; cycle < layout.repeats; ++cycle)
            require(sequence.append(source, 5, 5 + layout.firstEnd - 1) == 0 && sequence.blank(2) == 0
                        && sequence.append(source, 9, 9 + layout.cycleEnd - layout.secondStart - 1) == 0,
                    "quad source sequence failed");
        require(graph_.set_track(sequence, track + 1) == 0, "quad source track failed");
        Mlt::Transition affine(settings_, "affine");
        require(affine.is_valid(), "quad requires the maintained affine service");
        affine.set("rect", rectangles[track]);
        affine.set("distort", 1);
        affine.set("progressive", 1);
        affine.set("always_active", 1);
        graph_.plant_transition(affine, 0, track + 1);
    }
}

QByteArray QuadProbeVideo::rgbaFrame(int position)
{
    require(position >= 0 && position < layout_.end, "quad requested a frame beyond the sequence");
    auto frame = frameAt(graph_, position);
    auto format = mlt_image_rgba;
    int width = 640;
    int height = 360;
    const auto *image = frame->get_image(format, width, height);
    require(image && format == mlt_image_rgba && width == 640 && height == 360, "quad RGBA decode failed");
    return QByteArray(reinterpret_cast<const char *>(image), width * height * 4);
}

} // 命名空间 sceneforge::probe
