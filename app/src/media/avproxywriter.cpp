#include "avproxywriter.h"
#include "avprobeinput.h"
#include <QFile>
#include <cerrno>
#include <cstdio>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/pixdesc.h>
#include <libswscale/swscale.h>
}

namespace sceneforge::media {
struct AvProxyWriter::State {
    QFile file;
    const std::atomic_bool& cancelled;
    qint64 maximumBytes, expectedFrames, frames = 0;
    bool owned = false, finished = false;
    AVFormatContext* container = nullptr;
    AVCodecContext* encoder = nullptr;
    AVIOContext* io = nullptr;
    AVStream* stream = nullptr;
    AVFrame* scaled = av_frame_alloc();
    AVPacket* packet = av_packet_alloc();
    SwsContext* scaler = nullptr;
    State(const QString& path, qint64 limit, qint64 count, const std::atomic_bool& stop)
        : file(path), cancelled(stop), maximumBytes(limit), expectedFrames(count) {}
    ~State() {
        sws_freeContext(scaler); av_frame_free(&scaled); av_packet_free(&packet); avcodec_free_context(&encoder);
        avformat_free_context(container);
        if (io) av_freep(&io->buffer);
        avio_context_free(&io); file.close();
        if (owned) QFile::remove(file.fileName());
    }
    static int write(void* opaque, const uint8_t* data, int bytes) {
        auto& s = *static_cast<State*>(opaque);
        if (s.cancelled.load()) return AVERROR_EXIT;
        if (bytes < 0 || s.file.pos() < 0 || bytes > s.maximumBytes - s.file.pos()) return AVERROR(ENOSPC);
        return s.file.write(reinterpret_cast<const char*>(data), bytes) == bytes ? bytes : AVERROR(EIO);
    }
    static int64_t seek(void* opaque, int64_t offset, int origin) {
        auto& s = *static_cast<State*>(opaque);
        if (s.cancelled.load()) return AVERROR_EXIT;
        if (origin == AVSEEK_SIZE) return s.file.size();
        const auto mode = origin & ~AVSEEK_FORCE;
        const auto base = mode == SEEK_SET ? 0 : mode == SEEK_CUR ? s.file.pos() : mode == SEEK_END ? s.file.size() : -1;
        if (base < 0 || offset < -base || offset > s.maximumBytes - base) return AVERROR(EINVAL);
        const auto target = base + offset;
        return s.file.seek(target) ? target : AVERROR(EIO);
    }
    void drain() {
        while (true) {
            requireProbe(!cancelled.load(), QStringLiteral("视频代理生成已取消。"));
            const int code = avcodec_receive_packet(encoder, packet);
            if (code == AVERROR(EAGAIN) || code == AVERROR_EOF) return;
            checkProbeCode(code, QStringLiteral("代理画面编码失败"));
            av_packet_rescale_ts(packet, encoder->time_base, stream->time_base);
            packet->stream_index = stream->index;
            checkProbeCode(av_interleaved_write_frame(container, packet), QStringLiteral("代理文件写入失败或超过空间限额"));
            av_packet_unref(packet);
            checkProbeCode(io->error, QStringLiteral("代理文件写入失败"));
        }
    }
};
AvProxyWriter::AvProxyWriter(const QString& path, const DecodedStreamProbe& source, const VideoProxyPlan& plan,
    qint64 maximumBytes, const std::atomic_bool& cancelled)
    : m(std::make_unique<State>(path, maximumBytes, source.frameCount, cancelled))
{
    requireProbe(m->scaled && m->packet && m->file.open(QIODevice::WriteOnly | QIODevice::NewOnly),
        QStringLiteral("无法建立独占代理暂存文件。"));
    m->owned = true;
    checkProbeCode(avformat_alloc_output_context2(&m->container, nullptr, "matroska", nullptr), QStringLiteral("无法建立代理封装"));
    requireProbe(m->container, QStringLiteral("代理封装资源不足。"));
    auto* buffer = static_cast<unsigned char*>(av_malloc(65536));
    requireProbe(buffer, QStringLiteral("代理写入缓冲资源不足。"));
    m->io = avio_alloc_context(buffer, 65536, 1, m.get(), nullptr, State::write, State::seek);
    if (!m->io) { av_free(buffer); requireProbe(false, QStringLiteral("无法建立代理文件写入器。")); }
    m->container->pb = m->io; m->container->flags |= AVFMT_FLAG_CUSTOM_IO;
    const auto* codec = avcodec_find_encoder(AV_CODEC_ID_FFV1);
    requireProbe(codec, QStringLiteral("当前运行库没有 FFV1 代理编码器。"));
    m->encoder = avcodec_alloc_context3(codec); m->stream = avformat_new_stream(m->container, nullptr);
    requireProbe(m->encoder && m->stream, QStringLiteral("代理编码资源不足。"));
    const auto video = source.attributes["video"].toObject(); auto* encoder = m->encoder;
    encoder->width = plan.width; encoder->height = plan.height;
    encoder->pix_fmt = av_get_pix_fmt(video["pixelFormat"].toString().toLatin1().constData());
    encoder->time_base = {source.frameRate.denominator, source.frameRate.numerator};
    encoder->framerate = {source.frameRate.numerator, source.frameRate.denominator};
    encoder->sample_aspect_ratio = {plan.aspectNumerator, plan.aspectDenominator};
    encoder->colorspace = static_cast<AVColorSpace>(av_color_space_from_name(video["colorSpace"].toString().toLatin1().constData()));
    encoder->color_primaries = static_cast<AVColorPrimaries>(av_color_primaries_from_name(video["colorPrimaries"].toString().toLatin1().constData()));
    encoder->color_trc = static_cast<AVColorTransferCharacteristic>(av_color_transfer_from_name(video["colorTransfer"].toString().toLatin1().constData()));
    encoder->color_range = static_cast<AVColorRange>(av_color_range_from_name(video["colorRange"].toString().toLatin1().constData()));
    encoder->chroma_sample_location = static_cast<AVChromaLocation>(av_chroma_location_from_name(video["chromaLocation"].toString().toLatin1().constData()));
    encoder->field_order = AV_FIELD_PROGRESSIVE; encoder->level = 3; encoder->thread_count = 2; encoder->gop_size = 1;
    if (m->container->oformat->flags & AVFMT_GLOBALHEADER) encoder->flags |= AV_CODEC_FLAG_GLOBAL_HEADER;
    checkProbeCode(avcodec_open2(encoder, codec, nullptr), QStringLiteral("无法打开代理编码器"));
    checkProbeCode(avcodec_parameters_from_context(m->stream->codecpar, encoder), QStringLiteral("无法设置代理流参数"));
    m->stream->time_base = encoder->time_base; m->stream->avg_frame_rate = encoder->framerate;
    m->stream->sample_aspect_ratio = encoder->sample_aspect_ratio;
    checkProbeCode(avformat_write_header(m->container, nullptr), QStringLiteral("无法写入代理文件头"));
    auto* frame = m->scaled; frame->format = encoder->pix_fmt; frame->width = plan.width; frame->height = plan.height;
    frame->sample_aspect_ratio = encoder->sample_aspect_ratio;
    frame->colorspace = encoder->colorspace; frame->color_primaries = encoder->color_primaries;
    frame->color_trc = encoder->color_trc; frame->color_range = encoder->color_range; frame->chroma_location = encoder->chroma_sample_location;
    checkProbeCode(av_frame_get_buffer(frame, 32), QStringLiteral("无法分配代理画面"));
    m->scaler = sws_getContext(source.width, source.height, encoder->pix_fmt, plan.width, plan.height, encoder->pix_fmt,
        SWS_BICUBIC | SWS_ACCURATE_RND, nullptr, nullptr, nullptr);
    requireProbe(m->scaler, QStringLiteral("无法建立代理缩放器。"));
}
AvProxyWriter::~AvProxyWriter() = default;
void AvProxyWriter::append(const AVFrame* frame)
{
    requireProbe(!m->finished && m->frames < m->expectedFrames && !m->cancelled.load(), QStringLiteral("代理帧数越界或生成已取消。"));
    checkProbeCode(av_frame_make_writable(m->scaled), QStringLiteral("代理画面不可写"));
    requireProbe(sws_scale(m->scaler, frame->data, frame->linesize, 0, frame->height, m->scaled->data, m->scaled->linesize) == m->scaled->height,
        QStringLiteral("代理缩放未产生完整画面。"));
    m->scaled->pts = m->frames; m->scaled->duration = 1;
    checkProbeCode(avcodec_send_frame(m->encoder, m->scaled), QStringLiteral("无法编码代理画面"));
    m->drain(); ++m->frames;
}
void AvProxyWriter::finish()
{
    requireProbe(!m->finished && m->frames == m->expectedFrames, QStringLiteral("代理未完成全部源帧，不能发布。"));
    checkProbeCode(avcodec_send_frame(m->encoder, nullptr), QStringLiteral("无法完成代理编码")); m->drain();
    checkProbeCode(av_write_trailer(m->container), QStringLiteral("无法完成代理封装")); avio_flush(m->io);
    checkProbeCode(m->io->error, QStringLiteral("代理文件写入失败或空间不足"));
    requireProbe(m->file.flush() && !m->cancelled.load(), QStringLiteral("代理文件刷新失败或已取消。"));
    m->file.close(); m->finished = true;
}
void AvProxyWriter::publish(const QString& destination)
{
    requireProbe(m->finished && !m->cancelled.load() && m->file.rename(destination), QStringLiteral("代理目标已存在、无法发布或任务已取消。"));
    m->owned = false;
}
} // 命名空间 sceneforge::media
