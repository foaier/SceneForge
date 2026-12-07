#include "rationalsilenceproducer.h"
#include <cstdlib>

namespace sceneforge::probe {
namespace {
using SourceOwner = std::shared_ptr<RationalSilenceSource>;

int getFrame(mlt_producer producer, mlt_frame_ptr result, int) noexcept
{
    auto *owner = static_cast<SourceOwner *>(mlt_properties_get_data(
        MLT_PRODUCER_PROPERTIES(producer), "probe_silence_source", nullptr));
    if (!owner) return 1;
    *result = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    if (!*result) { (*owner)->failed = true; return 1; }
    try {
        const auto position = mlt_producer_position(producer);
        mlt_frame_set_position(*result, position);
        const auto &clock = (*owner)->clock;
        const int count = static_cast<int>(clock.sampleBoundary(position + 1) - clock.sampleBoundary(position));
        const int bytes = count * 2 * static_cast<int>(sizeof(float));
        void *pcm = std::calloc(static_cast<std::size_t>(count) * 2, sizeof(float));
        if (!pcm) { (*owner)->failed = true; return 1; }
        mlt_frame_set_audio(*result, pcm, mlt_audio_f32le, bytes, std::free);
        const auto properties = MLT_FRAME_PROPERTIES(*result);
        mlt_properties_set_int(properties, "audio_frequency", 48000);
        mlt_properties_set_int(properties, "audio_channels", 2);
        mlt_properties_set_int(properties, "audio_samples", count);
        mlt_producer_prepare_next(producer);
        return 0;
    } catch (...) {
        (*owner)->failed = true;
        return 1;
    }
}
} // 匿名命名空间

std::unique_ptr<Mlt::Producer> rationalSilenceProducer(Mlt::Profile &profile,
                                                     const std::shared_ptr<RationalSilenceSource> &source)
{
    require(source != nullptr, "rational silence source missing");
    auto raw = mlt_producer_new(profile.get_profile());
    require(raw != nullptr, "rational silence allocation failed");
    auto result = std::make_unique<Mlt::Producer>(raw);
    mlt_producer_close(raw);
    auto owner = std::make_unique<SourceOwner>(source);
    require(result->set("probe_silence_source", owner.get(), 0,
                [](void *value) { delete static_cast<SourceOwner *>(value); }) == 0,
            "rational silence ownership registration failed");
    owner.release();
    raw->get_frame = getFrame;
    Mlt::Filter conversion(profile, "audioconvert");
    require(conversion.is_valid() && result->attach(conversion) == 0, "rational silence converter missing");
    return result;
}

} // 命名空间 sceneforge::probe
