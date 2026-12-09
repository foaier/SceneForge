#include "avprobeframefacts.h"
#include "avprobeinput.h"
#include <QJsonArray>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <numeric>
#include <utility>
extern "C" {
#include <libavutil/pixdesc.h>
#include <libavutil/samplefmt.h>
}

namespace sceneforge::media {
namespace {
QString knownName(const char* name) { return name ? QString::fromUtf8(name) : QStringLiteral("unknown"); }
QJsonArray matrix(const uint8_t* data, size_t size)
{
    requireProbe(size == 9 * sizeof(int32_t), QStringLiteral("画面方向矩阵长度无效。"));
    QJsonArray result;
    for (int i = 0; i < 9; ++i) {
        int32_t value; std::memcpy(&value, data + i * sizeof(value), sizeof(value)); result.append(value);
    }
    return result;
}
QJsonObject videoAttributes(const AVFrame* frame, const AVStream* stream)
{
    const auto* streamMatrix = av_packet_side_data_get(stream->codecpar->coded_side_data,
        stream->codecpar->nb_coded_side_data, AV_PKT_DATA_DISPLAYMATRIX);
    const auto* frameMatrix = av_frame_get_side_data(frame, AV_FRAME_DATA_DISPLAYMATRIX);
    QJsonArray orientation;
    if (streamMatrix) orientation = matrix(streamMatrix->data, streamMatrix->size);
    if (frameMatrix) {
        const auto decoded = matrix(frameMatrix->data, frameMatrix->size);
        requireProbe(!streamMatrix || decoded == orientation, QStringLiteral("容器与解码画面的方向矩阵不一致。"));
        orientation = decoded;
    }
    const auto* pixel = av_pix_fmt_desc_get(static_cast<AVPixelFormat>(frame->format));
    requireProbe(pixel && !(pixel->flags & AV_PIX_FMT_FLAG_HWACCEL), QStringLiteral("无法核验实际像素格式。"));
    int depth = 0;
    for (int c = 0; c < pixel->nb_components; ++c) depth = std::max(depth, pixel->comp[c].depth);
    return {{"pixelFormat", knownName(av_get_pix_fmt_name(static_cast<AVPixelFormat>(frame->format)))},
        {"bitDepth", depth}, {"colorSpace", knownName(av_color_space_name(frame->colorspace))},
        {"colorPrimaries", knownName(av_color_primaries_name(frame->color_primaries))},
        {"colorTransfer", knownName(av_color_transfer_name(frame->color_trc))},
        {"colorRange", knownName(av_color_range_name(frame->color_range))},
        {"chromaLocation", knownName(av_chroma_location_name(frame->chroma_location))},
        {"aspectNumerator", frame->sample_aspect_ratio.num}, {"aspectDenominator", frame->sample_aspect_ratio.den},
        {"cropTop", static_cast<qint64>(frame->crop_top)}, {"cropBottom", static_cast<qint64>(frame->crop_bottom)},
        {"cropLeft", static_cast<qint64>(frame->crop_left)}, {"cropRight", static_cast<qint64>(frame->crop_right)},
        {"interlaced", bool(frame->flags & AV_FRAME_FLAG_INTERLACED)},
        {"topFieldFirst", bool(frame->flags & AV_FRAME_FLAG_TOP_FIELD_FIRST)},
        {"fieldOrder", static_cast<int>(stream->codecpar->field_order)},
        {"displayMatrixPresent", streamMatrix || frameMatrix}, {"displayMatrix", orientation}};
}
bool nearTick(qint64 a, qint64 b) { return std::abs(a - b) <= 1; }
std::pair<qint64, qint64> sampleTrim(const AVFrame* frame, bool enabled)
{
    if (!enabled) return {0, 0};
    const auto* skip = av_frame_get_side_data(frame, AV_FRAME_DATA_SKIP_SAMPLES);
    if (!skip) return {0, 0};
    requireProbe(skip->size == 10, QStringLiteral("声音容器跳采样标记长度异常。"));
    const auto leading = qFromLittleEndian<quint32>(skip->data);
    const auto trailing = qFromLittleEndian<quint32>(skip->data + 4);
    requireProbe(qint64(leading) + trailing <= frame->nb_samples,
        QStringLiteral("声音容器跳采样标记超出解码帧长度。"));
    return {leading, trailing};
}
qint64 presentedAudioSamples(const AVFrame* frame, const AVStream* stream, int sampleRate, bool trimPadding)
{
    const auto [leading, trailing] = sampleTrim(frame, trimPadding);
    auto samples = qint64(frame->nb_samples) - leading - trailing;
    if (trimPadding && frame->duration > 0) {
        const auto frameTimeBase = frame->time_base.num > 0 && frame->time_base.den > 0
            ? frame->time_base : stream->time_base;
        const auto durationSamples = av_rescale_q(frame->duration, frameTimeBase, AVRational{1, sampleRate});
        // AAC decoders may retain the last codec frame's padding in nb_samples even
        // when the container reports a shorter presented duration for that frame.
        if (durationSamples > 0) samples = std::min(samples, durationSamples);
    }
    return samples;
}
}
AvProbeFrameFacts::AvProbeFrameFacts(AVStream* stream, DecodedStreamProbe* result, bool trimAudioPadding)
    : m_stream(stream), m_result(result), m_trimAudioPadding(trimAudioPadding)
{
    const auto timeBase = stream->time_base;
    requireProbe(timeBase.num > 0 && timeBase.den > 0, QStringLiteral("媒体时间基无效。"));
    result->timeBaseNumerator = timeBase.num; result->timeBaseDenominator = timeBase.den;
    result->timestampsKnown = true; result->continuous = true;
    if (result->mediaType == "video") {
        auto rate = stream->avg_frame_rate;
        if (rate.num <= 0 || rate.den <= 0) rate = stream->r_frame_rate;
        if (rate.num > 0 && rate.den > 0) {
            const auto divisor = std::gcd(rate.num, rate.den); rate.num /= divisor; rate.den /= divisor;
            // 时间基过粗时不能据此证明固定帧率；保留未知状态供明确转码。
            if (rate.num >= rate.den && static_cast<qint64>(rate.num) <= 240LL * rate.den && rate.den <= 1001
                && av_rescale_q(1, av_inv_q(rate), timeBase) >= 2) {
                result->frameRate = {rate.num, rate.den}; result->constantFrameRate = true;
            }
        }
    }
}
AvProbeFrameFacts::~AvProbeFrameFacts() { av_channel_layout_uninit(&m_layout); }
void AvProbeFrameFacts::appendVideo(const AVFrame* frame)
{
    auto& p = *m_result;
    requireProbe(frame->width >= 16 && frame->height >= 16 && frame->width <= 8192 && frame->height <= 8192
        && static_cast<qint64>(frame->width) * frame->height <= 8192LL * 4320,
        QStringLiteral("实际画面尺寸超出本次解码范围。"));
    const auto attributes = videoAttributes(frame, m_stream);
    if (!p.frameCount) {
        p.width = frame->width; p.height = frame->height; m_format = frame->format;
        p.attributes.insert("video", attributes); p.progressive = !(frame->flags & AV_FRAME_FLAG_INTERLACED);
    } else requireProbe(frame->width == p.width && frame->height == p.height && frame->format == m_format
        && p.attributes.value("video").toObject() == attributes,
        QStringLiteral("实际画面中途改变了尺寸、像素、色彩、扫描或方向信息。"));
}
void AvProbeFrameFacts::appendAudio(const AVFrame* frame)
{
    auto& p = *m_result;
    requireProbe(frame->sample_rate >= 8000 && frame->sample_rate <= 192000 && frame->nb_samples > 0
        && frame->nb_samples <= 262144 && frame->ch_layout.nb_channels > 0 && frame->ch_layout.nb_channels <= 8
        && av_channel_layout_check(&frame->ch_layout), QStringLiteral("实际音频的采样率、声道或分块长度超出范围。"));
    if (!p.frameCount) {
        p.sampleRate = frame->sample_rate; p.channels = frame->ch_layout.nb_channels; m_format = frame->format;
        checkProbeCode(av_channel_layout_copy(&m_layout, &frame->ch_layout), QStringLiteral("无法记录实际声道布局"));
        char description[256]{};
        checkProbeCode(av_channel_layout_describe(&m_layout, description, sizeof(description)), QStringLiteral("无法描述实际声道布局"));
        p.attributes.insert("audio", QJsonObject{{"sampleFormat", knownName(av_get_sample_fmt_name(static_cast<AVSampleFormat>(frame->format)))},
            {"channelLayout", QString::fromUtf8(description)}, {"layoutOrder", static_cast<int>(m_layout.order)},
            {"sampleBasis", m_trimAudioPadding ? "decoded-presentation-after-skip-metadata-and-frame-duration"
                : "decoder-output-including-retained-padding"}});
    } else requireProbe(frame->sample_rate == p.sampleRate && frame->format == m_format
        && av_channel_layout_compare(&frame->ch_layout, &m_layout) == 0,
        QStringLiteral("实际音频中途改变了采样率、声道布局或采样格式。"));
}
void AvProbeFrameFacts::appendTiming(const AVFrame* frame)
{
    auto& p = *m_result; const auto timeBase = m_stream->time_base;
    auto timestamp = frame->pts;
    qint64 effectiveAudioSamples = frame->nb_samples;
    qint64 leadingAudioSamples = 0;
    if (p.mediaType == "audio") {
        const auto [leading, trailing] = sampleTrim(frame, m_trimAudioPadding);
        leadingAudioSamples = leading;
        effectiveAudioSamples = presentedAudioSamples(frame, m_stream, p.sampleRate, m_trimAudioPadding);
        if (m_trimAudioPadding && effectiveAudioSamples == 0) return;
        if (m_trimAudioPadding && timestamp != AV_NOPTS_VALUE)
            timestamp += av_rescale_q(leadingAudioSamples, AVRational{1, p.sampleRate}, timeBase);
    }
    const auto bound = av_rescale_q(86400, AVRational{1, 1}, timeBase);
    if (timestamp == AV_NOPTS_VALUE) {
        p.timestampsKnown = false; p.continuous = false; p.constantFrameRate = false; p.endKnown = false;
        m_previousTimestamp = AV_NOPTS_VALUE; return;
    }
    requireProbe(timestamp >= -bound && timestamp <= bound && frame->duration >= 0 && frame->duration <= bound,
        QStringLiteral("实际时间戳或帧时长超出核验范围。"));
    if (!m_haveTimestamp) { p.firstTimestamp = timestamp; m_haveTimestamp = true; }
    qint64 duration = frame->duration;
    if (p.mediaType == "audio") {
        duration = av_rescale_q(effectiveAudioSamples, AVRational{1, p.sampleRate}, timeBase);
        const auto expected = av_rescale_q(p.sampleCount, AVRational{1, p.sampleRate}, timeBase);
        if (!nearTick(timestamp - p.firstTimestamp, expected)) p.continuous = false;
    } else if (p.constantFrameRate) {
        const auto expected = av_rescale_q(p.frameCount,
            AVRational{p.frameRate.denominator, p.frameRate.numerator}, timeBase);
        if (!nearTick(timestamp - p.firstTimestamp, expected)) p.constantFrameRate = false;
    }
    if (m_previousTimestamp != AV_NOPTS_VALUE && (timestamp <= m_previousTimestamp
        || m_previousDuration <= 0 || !nearTick(timestamp, m_previousTimestamp + m_previousDuration))) p.continuous = false;
    p.endKnown = p.timestampsKnown && duration > 0;
    p.endTimestamp = p.endKnown ? timestamp + duration : 0;
    m_previousTimestamp = timestamp; m_previousDuration = duration;
}
void AvProbeFrameFacts::append(const AVFrame* frame)
{
    auto& p = *m_result;
    requireProbe(!(frame->flags & AV_FRAME_FLAG_CORRUPT) && !frame->decode_error_flags,
        QStringLiteral("解码器报告损坏帧，未采用部分结果。"));
    requireProbe(p.frameCount < 86400LL * 240, QStringLiteral("解码帧数超过资源上限。"));
    if (p.mediaType == "video") appendVideo(frame); else appendAudio(frame);
    appendTiming(frame);
    ++p.frameCount;
    if (p.mediaType == "audio") {
        const auto samples = presentedAudioSamples(frame, m_stream, p.sampleRate, m_trimAudioPadding);
        requireProbe(samples >= 0, QStringLiteral("容器填充核验得到负的有效声音采样数。"));
        requireProbe(p.sampleCount <= 86400LL * p.sampleRate - samples, QStringLiteral("有效声音采样超过 24 小时上限。"));
        p.sampleCount += samples;
    }
}
void AvProbeFrameFacts::finish()
{
    auto& p = *m_result;
    requireProbe(p.frameCount > 0, QStringLiteral("选定媒体流没有可解码帧。"));
    if (p.mediaType == "video" && p.constantFrameRate) {
        const auto expected = av_rescale_q(p.frameCount,
            AVRational{p.frameRate.denominator, p.frameRate.numerator}, m_stream->time_base);
        p.constantFrameRate = p.timestampsKnown && p.endKnown && p.continuous
            && nearTick(p.endTimestamp - p.firstTimestamp, expected);
    }
    if (!p.timestampsKnown) p.endKnown = p.continuous = p.constantFrameRate = false;
    if (!p.endKnown) p.endTimestamp = 0;
    p.attributes.insert("timestampBasis", "decoded-frame-pts");
    p.attributes.insert("timestampToleranceTicks", 1);
    p.attributes.insert("endBasis", p.mediaType == "audio" ? "decoded-sample-count" : "last-decoded-frame-duration");
}
} // 命名空间 sceneforge::media
