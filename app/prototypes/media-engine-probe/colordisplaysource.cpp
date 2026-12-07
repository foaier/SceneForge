#include "colordisplaysource.h"
#include "colordisplaytransform.h"
#include "probechecks.h"

#include <QFileInfo>

extern "C" {
#include <libavformat/avformat.h>
}

#include <cstdlib>
#include <cstring>

namespace sceneforge::probe {
namespace {

struct Demuxer {
    AVFormatContext *value = nullptr;
    ~Demuxer() { avformat_close_input(&value); }
};

ColorDisplayInput inspect(const QString &path)
{
    require(QFileInfo(path).isFile() && QFileInfo(path).size() <= 16 * 1024 * 1024,
            "color input missing or exceeds prototype limit");
    Demuxer input;
    require(avformat_open_input(&input.value, QFileInfo(path).absoluteFilePath().toUtf8().constData(),
                                 nullptr, nullptr) >= 0 && avformat_find_stream_info(input.value, nullptr) >= 0,
            "color source metadata unavailable");
    require(input.value->nb_streams == 1, "color probe requires one video-only stream");
    const AVStream *stream = input.value->streams[0];
    const AVCodecParameters *codec = stream->codecpar;
    require(codec->codec_type == AVMEDIA_TYPE_VIDEO && codec->codec_id == AV_CODEC_ID_FFV1
                && codec->format == AV_PIX_FMT_YUV420P10LE && codec->width == 320 && codec->height == 180
                && codec->color_range == AVCOL_RANGE_MPEG
                && av_cmp_q(stream->avg_frame_rate, AVRational{25, 1}) == 0
                && (codec->sample_aspect_ratio.num == 0
                    || av_cmp_q(codec->sample_aspect_ratio, AVRational{1, 1}) == 0),
            "unsupported color source format/range/rate/aspect");
    require(codec->field_order == AV_FIELD_PROGRESSIVE, "unsupported color/scan attributes in source header");
    // 读取容器的原始标签，MLT 的缺失原色回退不能被当成用户已经确认的色彩信息。
    return {codec->width, codec->height, codec->color_space, codec->color_primaries, codec->color_trc};
}

struct ColorSource {
    ColorDisplayInput input;
    Mlt::Profile nativeProfile;
    std::unique_ptr<Mlt::Producer> nativeSource;
    ColorDisplayTransform transform;
    std::shared_ptr<ColorSourceStatus> status;

    ColorSource(const QString &path, const std::shared_ptr<ColorSourceStatus> &value)
        : input(inspect(path)), nativeProfile(profile()), transform(input), status(value)
    {
        nativeProfile.set_width(320);
        nativeProfile.set_height(180);
        nativeProfile.set_colorspace(input.matrix == 9 ? 2020 : 709);
        nativeSource = std::make_unique<Mlt::Producer>(nativeProfile, "avformat", path.toUtf8().constData());
        require(nativeSource->is_valid() && nativeSource->get_length() == 12, "color source length mismatch");
        nativeSource->set("audio_index", -1);
    }
};

int getFrame(mlt_producer producer, mlt_frame_ptr result, int) noexcept
{
    auto *source = static_cast<ColorSource *>(mlt_properties_get_data(
        MLT_PRODUCER_PROPERTIES(producer), "probe_color_source", nullptr));
    // MLT 上层即使收到失败码也可能读取返回帧属性；始终返回有效空帧并锁定失败状态。
    // 输出层必须检查状态，不能把该空帧当成成功的测试图继续发布。
    *result = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    if (!*result || !source || !source->status->error.isEmpty())
        return 1;
    try {
        const int position = mlt_producer_position(producer);
        auto decoded = frameAt(*source->nativeSource, position);
        int width = 320;
        int height = 180;
        auto format = mlt_image_yuv420p10;
        const auto *pixels = decoded->get_image(format, width, height);
        require(pixels && format == mlt_image_yuv420p10 && width == 320 && height == 180
                    && decoded->get_int("progressive") == 1 && decoded->get_int("full_range") == 0
                    && decoded->get_int("color_trc") == source->input.transfer
                    && decoded->get_int("color_primaries") == source->input.primaries
                    && decoded->get_int("colorspace") == (source->input.matrix == 9 ? 2020 : 709),
                "decoded frame color/scan attributes differ from inspected source");
        const auto converted = source->transform.convert(pixels, position);
        const std::size_t bytes = converted.size() * sizeof(std::uint16_t);
        std::unique_ptr<void, decltype(&std::free)> buffer(std::malloc(bytes), &std::free);
        if (!buffer)
            throw std::bad_alloc();
        std::memcpy(buffer.get(), converted.data(), bytes);
        mlt_frame_set_position(*result, position);
        mlt_frame_set_image(*result, static_cast<uint8_t *>(buffer.release()), static_cast<int>(bytes), std::free);
        const auto properties = MLT_FRAME_PROPERTIES(*result);
        mlt_properties_set_int(properties, "format", mlt_image_rgba64);
        mlt_properties_set_int(properties, "width", 320);
        mlt_properties_set_int(properties, "height", 180);
        mlt_properties_set_int(properties, "progressive", 1);
        mlt_properties_set_int(properties, "colorspace", 709);
        mlt_properties_set_int(properties, "color_primaries", 1);
        mlt_properties_set_int(properties, "color_trc", 13);
        mlt_properties_set_int(properties, "full_range", 1);
        mlt_properties_set_double(properties, "aspect_ratio", 1);
        ++source->status->convertedFrames;
        mlt_producer_prepare_next(producer);
        return 0;
    } catch (const std::exception &error) {
        source->status->error = QString::fromUtf8(error.what());
        return 1;
    } catch (...) {
        source->status->error = QStringLiteral("unknown color conversion failure");
        return 1;
    }
}

} // 匿名命名空间

std::unique_ptr<Mlt::Producer> colorDisplaySource(Mlt::Profile &outputProfile, const QString &path,
                                                const std::shared_ptr<ColorSourceStatus> &status)
{
    require(status != nullptr, "color source status missing");
    auto source = std::make_unique<ColorSource>(path, status);
    const auto raw = mlt_producer_new(outputProfile.get_profile());
    require(raw != nullptr, "color producer allocation failed");
    auto producer = std::make_unique<Mlt::Producer>(raw);
    mlt_producer_close(raw);
    require(producer->set("probe_color_source", source.get(), 0,
                         [](void *value) { delete static_cast<ColorSource *>(value); }) == 0,
            "color source ownership registration failed");
    source.release();
    producer->set("length", 12);
    producer->set_in_and_out(0, 11);
    producer->set("eof", "pause");
    producer->set("meta.media.width", 320);
    producer->set("meta.media.height", 180);
    producer->set("aspect_ratio", 1.0);
    raw->get_frame = getFrame;
    return producer;
}

} // 命名空间 sceneforge::probe
