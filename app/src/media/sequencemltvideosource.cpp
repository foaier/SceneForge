#include "sequencemltvideosource.h"
#include "sequencevideocolor.h"
#include "frameratemapping.h"
#include <QFileInfo>
#include <QtEndian>
#include <cstdlib>
#include <algorithm>
#include <cstring>
#include <stdexcept>

namespace sceneforge::media {
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toUtf8().toStdString()); }
struct NativeSource {
    SequenceRenderSource source;
    SequenceDisplayInput input;
    Mlt::Profile profile;
    std::unique_ptr<Mlt::Producer> producer;
    std::unique_ptr<SequenceDisplayTransform> transform;
    NativeSource(const SequenceRenderSource& item, int width, int height, QSize canvasSize) : source(item) {
        const auto& decoded = item.proxy ? item.proxy->record.proxy : item.probe;
        const auto path = item.proxy ? item.proxy->path : item.originalPath;
        QString error; require(sequenceVideoDisplayInput(decoded, &input, &error), error);
        profile.set_width(input.width); profile.set_height(input.height);
        profile.set_frame_rate(item.probe.frameRate.numerator, item.probe.frameRate.denominator);
        profile.set_sample_aspect(input.aspectNumerator, input.aspectDenominator);
        profile.set_progressive(1); profile.set_colorspace(input.matrix == 9 ? 2020 : 709); profile.set_explicit(1);
        producer = std::make_unique<Mlt::Producer>(profile, "avformat", path.toUtf8().constData());
        require(producer->is_valid(), QStringLiteral("无法打开实际视频解码来源。"));
        producer->set("audio_index", -1); producer->set("video_index", decoded.streamIndex); producer->set("threads", 2);
        producer->set("length", int(item.probe.frameCount)); producer->set_in_and_out(0, int(item.probe.frameCount - 1));
        transform = std::make_unique<SequenceDisplayTransform>(input, width, height, canvasSize);
    }
    QByteArray frame(qint64 position) {
        const auto path = source.proxy ? source.proxy->path : source.originalPath;
        require(position >= 0 && position < source.probe.frameCount && QFileInfo::exists(path), QStringLiteral("视频源帧越界或来源已丢失。"));
        require(producer->seek(int(position)) == 0, QStringLiteral("实际视频源帧定位失败。"));
        std::unique_ptr<Mlt::Frame> decoded(producer->get_frame());
        require(decoded && decoded->is_valid(), QStringLiteral("无法取得实际视频帧。"));
        int width = input.width, height = input.height; auto format = mlt_image_yuv420p10;
        const auto* pixels = decoded->get_image(format, width, height);
        require(pixels && format == mlt_image_yuv420p10 && width == input.width && height == input.height
            && !decoded->get_int("test_image") && decoded->get_int("progressive") == 1
            && decoded->get_int("full_range") == (input.range == 2 ? 1 : 0)
            && decoded->get_int("color_trc") == input.transfer && decoded->get_int("color_primaries") == input.primaries
            && decoded->get_int("colorspace") == (input.matrix == 9 ? 2020 : 709), QStringLiteral("实际解码画面的格式、色彩或扫描信息与来源不符。"));
        return transform->convert(pixels);
    }
};
struct SourceBinding {
    const SequenceRenderSource* source;
    std::shared_ptr<SequenceVideoSourcePool> pool;
    int width, height;
    FrameRate timelineRate;
    std::optional<project::SequenceVideoClip> clip;
};
int getImage(mlt_frame frame, uint8_t** image, mlt_image_format* format, int* width, int* height, int) noexcept
{
    auto* binding = static_cast<SourceBinding*>(mlt_frame_pop_service(frame));
    if (!binding || !binding->pool->error.isEmpty()) return 1;
    try {
        auto position = mlt_properties_get_int64(MLT_FRAME_PROPERTIES(frame), "sceneforge_source_frame");
        if (binding->source) {
            position = project::sequenceVideoSourcePosition(*binding->clip, binding->timelineRate, position);
        }
        const auto pixels = binding->pool->render(binding->source, position);
        std::unique_ptr<void, decltype(&std::free)> memory(std::malloc(size_t(pixels.size())), &std::free);
        if (!memory) throw std::bad_alloc();
        std::memcpy(memory.get(), pixels.constData(), size_t(pixels.size()));
        *image = static_cast<uint8_t*>(memory.release()); *format = mlt_image_rgba64; *width = binding->width; *height = binding->height;
        mlt_frame_set_image(frame, *image, int(pixels.size()), std::free); return 0;
    } catch (const std::exception& exception) { binding->pool->error = QString::fromUtf8(exception.what()); return 1; }
    catch (...) { binding->pool->error = QStringLiteral("实际视频帧转换异常。"); return 1; }
}
int getFrame(mlt_producer producer, mlt_frame_ptr result, int) noexcept
{
    auto* binding = static_cast<SourceBinding*>(mlt_properties_get_data(MLT_PRODUCER_PROPERTIES(producer), "sceneforge_video_source", nullptr));
    *result = mlt_frame_init(MLT_PRODUCER_SERVICE(producer));
    if (!*result || !binding || !binding->pool->error.isEmpty()) return 1;
    mlt_frame_set_position(*result, mlt_producer_position(producer));
    const auto properties = MLT_FRAME_PROPERTIES(*result);
    // playlist 会改写帧的时间线位置；延迟解码必须保存原始源帧坐标。
    mlt_properties_set_int64(properties, "sceneforge_source_frame", mlt_producer_position(producer));
    mlt_properties_set_int(properties, "format", mlt_image_rgba64);
    mlt_properties_set_int(properties, "width", binding->width); mlt_properties_set_int(properties, "height", binding->height);
    mlt_properties_set_int(properties, "progressive", 1); mlt_properties_set_int(properties, "colorspace", 709);
    mlt_properties_set_int(properties, "color_primaries", 1); mlt_properties_set_int(properties, "color_trc", 13);
    mlt_properties_set_int(properties, "full_range", 1); mlt_properties_set_double(properties, "aspect_ratio", 1);
    mlt_properties_set_int(properties, "test_image", 0);
    mlt_frame_push_service(*result, binding); mlt_frame_push_get_image(*result, getImage);
    mlt_producer_prepare_next(producer); return 0;
}
}
struct SequenceVideoSourcePool::State {
    int width, height;
    QSize canvasSize;
    std::shared_ptr<std::atomic_bool> cancelled;
    std::unique_ptr<NativeSource> native;
};
SequenceVideoSourcePool::SequenceVideoSourcePool(int width, int height, std::shared_ptr<std::atomic_bool> cancelled, QSize canvasSize)
    : m_state(std::make_unique<State>(State{width, height, canvasSize, std::move(cancelled), {}})) {}
SequenceVideoSourcePool::~SequenceVideoSourcePool() = default;
QByteArray SequenceVideoSourcePool::render(const SequenceRenderSource* source, qint64 position)
{
    auto& state = *m_state;
    require(state.cancelled && !state.cancelled->load(), QStringLiteral("序列画面渲染已取消。"));
    if (!source) {
        QByteArray pixels(qsizetype(state.width) * state.height * 8, '\0');
        for (qsizetype offset = 6; offset < pixels.size(); offset += 8) qToLittleEndian<quint16>(65535, pixels.data() + offset);
        return pixels;
    }
    if (!state.native || state.native->source.assetId != source->assetId || state.native->source.probe.streamIndex != source->probe.streamIndex) {
        state.native.reset(); state.native = std::make_unique<NativeSource>(*source, state.width, state.height, state.canvasSize);
    }
    auto pixels = state.native->frame(position);
    require(!state.cancelled->load(), QStringLiteral("序列画面渲染已取消。")); return pixels;
}
SequenceEffectLayer SequenceVideoSourcePool::renderLayer(const SequenceRenderSource& source, qint64 position,
    const QList<project::SequenceVideoEffect>& effects)
{
    const auto pixels = render(&source, position); auto& state = *m_state;
    const QImage borrowed(reinterpret_cast<const uchar*>(pixels.constData()), state.width, state.height, state.width * 8, QImage::Format_RGBA64);
    SequenceEffectLayer layer; QString failure;
    require(renderSequenceVideoEffects(borrowed.copy(), state.canvasSize.isEmpty() ? QSize(state.width, state.height) : state.canvasSize,
        state.native->transform->contentArea(), position, effects, &layer, &failure), failure);
    require(!state.cancelled->load(), QStringLiteral("画面效果处理已取消。")); return layer;
}
std::unique_ptr<Mlt::Producer> sequenceVideoSource(Mlt::Profile& profile, const SequenceRenderSource* source,
    qint64 length, const std::shared_ptr<SequenceVideoSourcePool>& pool, const project::SequenceVideoClip* clip)
{
    require((source != nullptr) == (clip != nullptr), QStringLiteral("视频来源与片段映射不一致。"));
    const auto raw = mlt_producer_new(profile.get_profile()); require(raw != nullptr, QStringLiteral("无法建立序列视频源。"));
    auto producer = std::make_unique<Mlt::Producer>(raw); mlt_producer_close(raw);
    auto binding = std::make_unique<SourceBinding>(SourceBinding{source, pool, profile.width(), profile.height(),
        {profile.frame_rate_num(), profile.frame_rate_den()}, clip ? std::optional(*clip) : std::nullopt});
    require(producer->set("sceneforge_video_source", binding.get(), 0, [](void* value) { delete static_cast<SourceBinding*>(value); }) == 0,
        QStringLiteral("无法登记序列画面来源。"));
    binding.release(); raw->get_frame = getFrame;
    producer->set("length", int(length)); producer->set("eof", "pause"); producer->set("hide", 2);
    require(producer->set_in_and_out(0, int(length - 1)) == 0, QStringLiteral("无法设置实际源帧范围。"));
    producer->set("meta.media.width", profile.width()); producer->set("meta.media.height", profile.height()); producer->set("aspect_ratio", 1.0);
    return producer;
}
} // 命名空间 sceneforge::media
