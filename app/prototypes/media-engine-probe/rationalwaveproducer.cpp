#include "rationalwaveproducer.h"
#include "../../src/media/pcmsample.h"

#include <cstdlib>

namespace sceneforge::probe {
namespace {
using SourceOwner = std::shared_ptr<RationalWaveSource>;

int fillAudio(RationalWaveSource *source, mlt_frame frame) noexcept
{
    try {
        // MLT 可能继续请求失败来源的后续帧。保留首个错误，不能被成功读盘清空。
        if (source->failed.load()) return 1;
        if (source->cancelled.load()) {
            source->error = QStringLiteral("原型读取已取消");
            return 1;
        }
        const auto position = mlt_properties_get_int(MLT_FRAME_PROPERTIES(frame), "probe_source_frame");
        const auto first = source->clock.sampleBoundary(source->timelineStart + position);
        const auto end = source->clock.sampleBoundary(source->timelineStart + position + 1);
        const auto sourceStart = source->clock.sampleBoundary(source->timelineStart);
        QByteArray pcm;
        const auto &path = position == source->unavailableFrame ? source->unavailablePath : source->path;
        if (!media::readWaveAudioFrames(path, source->format, source->sourceSampleIn + first - sourceStart,
                                       source->sourceSampleIn + end - sourceStart, &pcm, &source->error))
            return 1;
        const int count = static_cast<int>(end - first);
        const int bytes = count * 2 * static_cast<int>(sizeof(float));
        auto *output = static_cast<float *>(std::malloc(static_cast<std::size_t>(bytes)));
        if (!output) {
            source->error = QStringLiteral("原型声音缓冲分配失败");
            return 1;
        }
        for (int sample = 0; sample < count * 2; ++sample) {
            double value = 0;
            if (!media::decodePcmSample(pcm.constData() + sample * (source->format.bitsPerSample / 8), source->format, &value)) {
                std::free(output);
                source->error = QStringLiteral("原型 PCM 样本无效");
                return 1;
            }
            output[sample] = static_cast<float>(value);
        }
        mlt_frame_set_audio(frame, output, mlt_audio_f32le, bytes, std::free);
        const auto properties = MLT_FRAME_PROPERTIES(frame);
        mlt_properties_set_int(properties, "audio_frequency", 48000);
        mlt_properties_set_int(properties, "audio_channels", 2);
        mlt_properties_set_int(properties, "audio_samples", count);
        source->framesRead.fetch_add(1);
        return 0;
    } catch (...) {
        source->error = QStringLiteral("原型声音范围或读取异常");
        return 1;
    }
}

int getFrame(mlt_producer producer, mlt_frame_ptr result, int) noexcept
{
    auto *owner = static_cast<SourceOwner *>(mlt_properties_get_data(
        MLT_PRODUCER_PROPERTIES(producer), "probe_source", nullptr));
    *result = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    if (!*result)
        return 1;
    const int position = mlt_producer_position(producer);
    mlt_frame_set_position(*result, position);
    mlt_properties_set_int(MLT_FRAME_PROPERTIES(*result), "probe_source_frame", position);
    // 预填充单帧有界 PCM，避免 C 接口把函数指针装进 void* 的非可移植回调栈。
    const int error = fillAudio(owner->get(), *result);
    if (error) (*owner)->failed.store(true);
    mlt_producer_prepare_next(producer);
    return error;
}

} // 匿名命名空间

std::unique_ptr<Mlt::Producer> rationalWaveProducer(Mlt::Profile &profile,
                                                  const std::shared_ptr<RationalWaveSource> &source)
{
    require(source && source->format.channels == 2 && source->format.sampleRate == 48000
                && media::supportedPcmFormat(source->format)
                && source->sourceSampleIn >= 0 && source->sourceSampleIn < source->format.frameCount,
            "rational WAV prototype requires supported stereo 48 kHz PCM and a valid source in point");
    auto raw = mlt_producer_new(profile.get_profile());
    require(raw != nullptr, "rational WAV producer allocation failed");
    auto result = std::make_unique<Mlt::Producer>(raw);
    mlt_producer_close(raw); // 包装器已取得引用，释放工厂返回的初始引用。
    auto owner = std::make_unique<SourceOwner>(source);
    require(result->set("probe_source", owner.get(), 0, [](void *value) { delete static_cast<SourceOwner *>(value); }) == 0,
            "rational WAV source ownership registration failed");
    owner.release();
    raw->get_frame = getFrame;
    return result;
}

} // 命名空间 sceneforge::probe
