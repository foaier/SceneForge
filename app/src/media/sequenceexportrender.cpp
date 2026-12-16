#include "sequenceexportrender.h"

#include "sequencemltaudiograph.h"
#include "sequencemltvideograph.h"
#include "sequenceexportplan.h"
#include "sequenceexportprogress.h"
#include "sequencerendersnapshot.h"
#include "../platform/mediatemporarydirectory.h"

#include <QFile>
#include <QCryptographicHash>
#include <QFileInfo>
#include <QStorageInfo>
#include <QImage>
#include <QPainter>
#include <QFontMetrics>
#include <QtEndian>
#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <cstdint>
#include <memory>
#include <numeric>
#include <cstring>
#include <stdexcept>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/error.h>
#include <libavutil/imgutils.h>
#include <libavutil/opt.h>
#include <libswscale/swscale.h>
}

namespace sceneforge::media {
namespace {
constexpr qint64 maximumFileBytes = maximumSequenceExportFileBytes;
constexpr int audioFrameSamples = 1024;

[[noreturn]] void raise(const QString& message)
{ throw std::runtime_error(message.toUtf8().constData()); }

void require(bool condition, const QString& message)
{ if (!condition) raise(message); }

QString avMessage(int code)
{
    char buffer[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(code, buffer, sizeof(buffer));
    return QString::fromUtf8(buffer);
}

void checkAv(int code, const QString& message)
{ if (code < 0) raise(message + QStringLiteral("（") + avMessage(code) + QStringLiteral("）")); }

double srgbToLinear(double value)
{ return value <= 0.04045 ? value / 12.92 : std::pow((value + 0.055) / 1.055, 2.4); }

double linearToRec709(double value)
{ return value < 0.018 ? 4.5 * value : 1.099 * std::pow(value, 0.45) - 0.099; }

quint16 convertTransfer(quint16 input)
{
    const double encoded = double(input) / 65535.0;
    return quint16(std::clamp(std::llround(std::clamp(linearToRec709(srgbToLinear(encoded)), 0.0, 1.0) * 65535.0), 0LL, 65535LL));
}

struct AvResources {
    AVFormatContext* format = nullptr;
    AVCodecContext* video = nullptr;
    AVCodecContext* audio = nullptr;
    AVStream* videoStream = nullptr;
    AVStream* audioStream = nullptr;
    AVFrame* videoFrame = nullptr;
    AVFrame* audioFrame = nullptr;
    AVPacket* packet = nullptr;
    SwsContext* scaler = nullptr;
    bool headerWritten = false;
    ~AvResources()
    {
        sws_freeContext(scaler);
        av_frame_free(&videoFrame);
        av_frame_free(&audioFrame);
        av_packet_free(&packet);
        avcodec_free_context(&video);
        avcodec_free_context(&audio);
        if (format) {
            if (format->pb) avio_closep(&format->pb);
            avformat_free_context(format);
        }
    }
};

class SequenceFileWriter final {
public:
    SequenceFileWriter(const QString& path, const SequenceExportPlan& plan, const SequenceExportOptions& options,
        QSize sequenceSize, const std::atomic_bool& cancelled)
        : m_path(path), m_plan(plan), m_cancelled(cancelled)
    {
        m_master = options.profile != QStringLiteral("mp4_h264");
        const auto* encoder = options.profile == QStringLiteral("prores_422_hq") ? "prores_ks"
            : options.profile == QStringLiteral("dnxhr_hqx") ? "dnxhd" : "libopenh264";
        const auto* videoCodec = avcodec_find_encoder_by_name(encoder);
        const auto* audioCodec = avcodec_find_encoder(m_master ? AV_CODEC_ID_PCM_S24LE : AV_CODEC_ID_AAC);
        require(videoCodec && audioCodec, QStringLiteral("固定 FFmpeg 运行库缺少所选视频或声音编码器。"));
        const auto container = sequenceExportContainer(options.profile).toUtf8();
        checkAv(avformat_alloc_output_context2(&m_av.format, nullptr, container.constData(), path.toUtf8().constData()),
            QStringLiteral("无法建立 MP4 封装器。"));
        require(m_av.format != nullptr, QStringLiteral("无法分配 MP4 封装器。"));

        m_av.video = avcodec_alloc_context3(videoCodec);
        m_av.videoStream = avformat_new_stream(m_av.format, nullptr);
        require(m_av.video && m_av.videoStream, QStringLiteral("无法分配 H.264 输出流。"));
        auto* video = m_av.video;
        video->width = plan.encodedSize.width(); video->height = plan.encodedSize.height();
        video->pix_fmt = m_master ? AV_PIX_FMT_YUV422P10LE : AV_PIX_FMT_YUV420P;
        video->time_base = AVRational{plan.frameRate.denominator, plan.frameRate.numerator};
        video->framerate = AVRational{plan.frameRate.numerator, plan.frameRate.denominator};
        video->bit_rate = options.videoBitrate; video->thread_count = 2; video->gop_size = 50; video->max_b_frames = 0;
        video->color_range = AVCOL_RANGE_MPEG; video->colorspace = AVCOL_SPC_BT709;
        video->color_primaries = AVCOL_PRI_BT709; video->color_trc = AVCOL_TRC_BT709;
        const auto sarNumerator = qint64(sequenceSize.width()) * plan.encodedSize.height();
        const auto sarDenominator = qint64(sequenceSize.height()) * plan.encodedSize.width();
        const auto divisor = std::gcd(sarNumerator, sarDenominator);
        video->sample_aspect_ratio = AVRational{int(sarNumerator / divisor), int(sarDenominator / divisor)};
        video->profile = options.profile == QStringLiteral("prores_422_hq") ? AV_PROFILE_PRORES_HQ
            : options.profile == QStringLiteral("dnxhr_hqx") ? AV_PROFILE_DNXHR_HQX : AV_PROFILE_H264_HIGH;
        AVDictionary* videoOptions = nullptr;
        if (m_master) {
            av_dict_set(&videoOptions, "profile", options.profile == QStringLiteral("prores_422_hq") ? "3" : "4", 0);
            video->bit_rate = 0;
        } else av_dict_set(&videoOptions, "rc_mode", "bitrate", 0);
        const int videoOpen = avcodec_open2(video, videoCodec, &videoOptions);
        av_dict_free(&videoOptions);
        checkAv(videoOpen, QStringLiteral("无法启动所选视频编码器。"));
        m_av.videoStream->time_base = video->time_base;
        m_av.videoStream->avg_frame_rate = video->framerate;
        m_av.videoStream->sample_aspect_ratio = video->sample_aspect_ratio;
        checkAv(avcodec_parameters_from_context(m_av.videoStream->codecpar, video), QStringLiteral("无法设置 H.264 输出参数。"));
        m_av.videoStream->codecpar->codec_tag = 0;

        m_av.audio = avcodec_alloc_context3(audioCodec);
        m_av.audioStream = avformat_new_stream(m_av.format, nullptr);
        require(m_av.audio && m_av.audioStream, QStringLiteral("无法分配 AAC 输出流。"));
        auto* audio = m_av.audio;
        audio->sample_rate = 48000; audio->sample_fmt = m_master ? AV_SAMPLE_FMT_S32 : AV_SAMPLE_FMT_FLTP;
        audio->time_base = AVRational{1, 48000}; audio->bit_rate = 192000; audio->thread_count = 1;
        av_channel_layout_default(&audio->ch_layout, options.audioChannels);
        AVDictionary* audioOptions = nullptr;
        if (!m_master) av_dict_set(&audioOptions, "profile", "aac_low", 0);
        const int audioOpen = avcodec_open2(audio, audioCodec, &audioOptions);
        av_dict_free(&audioOptions);
        checkAv(audioOpen, QStringLiteral("无法启动 AAC 编码器。"));
        m_audioCodec = audioCodec;
        m_av.audioStream->time_base = audio->time_base;
        checkAv(avcodec_parameters_from_context(m_av.audioStream->codecpar, audio), QStringLiteral("无法设置 AAC 输出参数。"));
        m_av.audioStream->codecpar->codec_tag = 0;
        m_av.audioStream->codecpar->initial_padding = audio->initial_padding;
        if (!m_master) {
        require(audio->frame_size > 0 && audio->initial_padding >= 0,
            QStringLiteral("AAC 编码器没有提供可核验的帧与起始填充规格。"));
        const qint64 codedSamples = ((plan.audioSampleCount + audio->initial_padding + audio->frame_size - 1)
            / audio->frame_size) * audio->frame_size;
        const qint64 trailingPadding = codedSamples - audio->initial_padding - plan.audioSampleCount;
        require(trailingPadding >= 0 && trailingPadding < audio->frame_size,
            QStringLiteral("AAC 输出末帧填充无法按编码帧精确计算。"));
        m_audioTrailingPadding = int(trailingPadding);
        m_av.audioStream->codecpar->trailing_padding = m_audioTrailingPadding;
        }

        m_av.videoFrame = av_frame_alloc(); m_av.audioFrame = av_frame_alloc(); m_av.packet = av_packet_alloc();
        require(m_av.videoFrame && m_av.audioFrame && m_av.packet, QStringLiteral("无法分配有界的成片编码缓冲。"));
        m_av.videoFrame->format = video->pix_fmt; m_av.videoFrame->width = video->width; m_av.videoFrame->height = video->height;
        m_av.videoFrame->sample_aspect_ratio = video->sample_aspect_ratio;
        m_av.videoFrame->color_range = video->color_range; m_av.videoFrame->colorspace = video->colorspace;
        m_av.videoFrame->color_primaries = video->color_primaries; m_av.videoFrame->color_trc = video->color_trc;
        checkAv(av_frame_get_buffer(m_av.videoFrame, 32), QStringLiteral("无法分配 H.264 画面缓冲。"));
        m_av.audioFrame->format = audio->sample_fmt; m_av.audioFrame->sample_rate = audio->sample_rate;
        checkAv(av_channel_layout_copy(&m_av.audioFrame->ch_layout, &audio->ch_layout), QStringLiteral("无法设置 AAC 声道布局。"));
        m_av.audioFrame->nb_samples = audioFrameSamples;
        checkAv(av_frame_get_buffer(m_av.audioFrame, 0), QStringLiteral("无法分配 AAC 声音缓冲。"));
        m_av.scaler = sws_getContext(plan.encodedSize.width(), plan.encodedSize.height(), AV_PIX_FMT_RGBA64LE,
            video->width, video->height, video->pix_fmt, SWS_BICUBIC | SWS_ACCURATE_RND, nullptr, nullptr, nullptr);
        require(m_av.scaler, QStringLiteral("无法建立 SDR Rec.709 编码转换。"));
        if (!(m_av.format->oformat->flags & AVFMT_NOFILE))
            checkAv(avio_open(&m_av.format->pb, path.toUtf8().constData(), AVIO_FLAG_WRITE), QStringLiteral("无法打开成片暂存文件。"));
        AVDictionary* muxOptions = nullptr;
        av_dict_set(&muxOptions, "movflags", options.fileMetadata.isEmpty() ? "+faststart" : "+faststart+use_metadata_tags", 0);
        if (!options.fileMetadata.isEmpty())
            av_dict_set(&m_av.format->metadata, "sceneforge_provenance", options.fileMetadata.toUtf8().constData(), 0);
        const int header = avformat_write_header(m_av.format, &muxOptions); av_dict_free(&muxOptions);
        checkAv(header, QStringLiteral("无法写入 MP4 文件头。"));
        m_av.headerWritten = true;
    }

    ~SequenceFileWriter()
    {
        if (!m_keepOutput) QFile::remove(m_path);
    }

    void writeVideo(const SequenceVideoFrame& picture, qint64 frameIndex)
    {
        checkActive();
        require(picture.width == m_plan.renderSize.width() && picture.height == m_plan.renderSize.height()
            && picture.rgba64.size() == qint64(picture.width) * picture.height * 8,
            QStringLiteral("画面帧尺寸或像素长度与导出规格不符。"));
        checkAv(av_frame_make_writable(m_av.videoFrame), QStringLiteral("H.264 帧缓冲不可写。"));
        const int width = m_plan.encodedSize.width(), height = m_plan.encodedSize.height();
        const qint64 rowBytes = qint64(width) * 8;
        QByteArray canvas(int(rowBytes * height), '\0');
        for (int y = 0; y < height; ++y) {
            auto* row = canvas.data() + qint64(y) * rowBytes;
            // 新补的边缘是 Rec.709 黑场；alpha 保持不透明，H.264 4:2:0 要求偶数尺寸。
            for (int x = 0; x < width; ++x) qToLittleEndian<quint16>(65535, row + qint64(x) * 8 + 6);
            if (y < picture.height) {
                std::memcpy(row, picture.rgba64.constData() + qint64(y) * picture.width * 8, qint64(picture.width) * 8);
                if (width > picture.width) {
                    const auto* edge = row + qint64(picture.width - 1) * 8;
                    std::memcpy(row + qint64(picture.width) * 8, edge, 8);
                }
            }
        }
        if (height > picture.height)
            std::memcpy(canvas.data() + qint64(picture.height) * rowBytes,
                canvas.constData() + qint64(picture.height - 1) * rowBytes, rowBytes);
        for (int y = 0; y < height; ++y) {
            auto* row = canvas.data() + qint64(y) * rowBytes;
            for (int x = 0; x < width; ++x) for (int channel = 0; channel < 3; ++channel) {
                auto* sample = row + qint64(x) * 8 + channel * 2;
                qToLittleEndian<quint16>(convertTransfer(qFromLittleEndian<quint16>(sample)), sample);
            }
        }
        const uint8_t* source[] = {reinterpret_cast<const uint8_t*>(canvas.constData()), nullptr, nullptr, nullptr};
        const int sourceStride[] = {width * 8, 0, 0, 0};
        require(sws_scale(m_av.scaler, source, sourceStride, 0, height, m_av.videoFrame->data,
            m_av.videoFrame->linesize) == height, QStringLiteral("Rec.709 画面转换未产生完整输出帧。"));
        m_av.videoFrame->pts = frameIndex;
        checkAv(avcodec_send_frame(m_av.video, m_av.videoFrame), QStringLiteral("H.264 帧编码失败。"));
        drain(m_av.video, m_av.videoStream);
        ++m_videoFrames;
    }

    void writeAudio(const std::array<float, 2>& stereo, int sourceChannels)
    {
        checkActive();
        const int targetChannels = m_av.audio->ch_layout.nb_channels;
        const float mono = sourceChannels == 1 ? stereo[0] : float((double(stereo[0]) + double(stereo[1])) * 0.5);
        if (targetChannels == 1) m_audioPlanes[0][m_audioBuffered] = mono;
        else if (sourceChannels == 1) {
            m_audioPlanes[0][m_audioBuffered] = stereo[0]; m_audioPlanes[1][m_audioBuffered] = stereo[0];
        } else {
            m_audioPlanes[0][m_audioBuffered] = stereo[0]; m_audioPlanes[1][m_audioBuffered] = stereo[1];
        }
        ++m_audioBuffered; ++m_audioSamples;
        if (m_audioBuffered == audioFrameSamples) flushAudioFrame(audioFrameSamples);
    }

    void finish(qint64 expectedVideoFrames, qint64 expectedAudioSamples)
    {
        checkActive();
        require(m_videoFrames == expectedVideoFrames && m_audioSamples == expectedAudioSamples,
            QStringLiteral("音画样本数量与导出计划不一致。"));
        if (m_audioBuffered > 0) {
            const int valid = m_audioBuffered;
            if (!m_master && !(m_audioCodec->capabilities & AV_CODEC_CAP_SMALL_LAST_FRAME))
                raise(QStringLiteral("当前 AAC 编码器不支持精确末帧长度，已取消成片。"));
            flushAudioFrame(valid);
        }
        checkAv(avcodec_send_frame(m_av.video, nullptr), QStringLiteral("无法结束 H.264 视频编码。"));
        drain(m_av.video, m_av.videoStream);
        checkAv(avcodec_send_frame(m_av.audio, nullptr), QStringLiteral("无法结束 AAC 声音编码。"));
        drain(m_av.audio, m_av.audioStream, !m_master);
        m_av.audio->trailing_padding = m_audioTrailingPadding;
        m_av.audioStream->codecpar->trailing_padding = m_audioTrailingPadding;
        m_av.audioStream->duration = av_rescale_q(m_audioSamples, AVRational{1, 48000}, m_av.audioStream->time_base);
        checkAv(av_write_trailer(m_av.format), QStringLiteral("无法完成 MP4 文件封装。"));
        if (m_av.format->pb) checkAv(avio_closep(&m_av.format->pb), QStringLiteral("MP4 文件刷新失败。"));
        const QFileInfo info(m_path);
        require(info.isFile() && !info.isSymLink() && !info.isJunction() && info.size() > 0 && info.size() <= maximumFileBytes,
            QStringLiteral("成片为空或超过 8 GiB 上限。"));
    }

    void keepOutput() { m_keepOutput = true; }

    qint64 videoFrames() const { return m_videoFrames; }
    qint64 audioSamples() const { return m_audioSamples; }

private:
    void checkActive() const
    { require(!m_cancelled.load(), QStringLiteral("成片生成已取消，未发布文件。")); }

    void flushAudioFrame(int count)
    {
        checkAv(av_frame_make_writable(m_av.audioFrame), QStringLiteral("AAC 帧缓冲不可写。"));
        m_av.audioFrame->nb_samples = count;
        const int channels = m_av.audio->ch_layout.nb_channels;
        if (m_master) {
            // PCM_S24LE consumes packed signed 32-bit samples and writes the high 24 bits.
            for (int sample = 0; sample < count; ++sample) for (int channel = 0; channel < channels; ++channel) {
                const auto value = std::clamp(double(m_audioPlanes[channel][sample]), -1.0, 1.0);
                const qint32 converted = qint32(std::clamp(std::llround(value * 2147483648.0), -2147483648LL, 2147483647LL));
                std::memcpy(m_av.audioFrame->data[0] + (sample * channels + channel) * 4, &converted, 4);
            }
        } else for (int channel = 0; channel < channels; ++channel)
            std::memcpy(m_av.audioFrame->data[channel], m_audioPlanes[channel].data(), size_t(count) * sizeof(float));
        m_av.audioFrame->pts = m_audioSamples - count;
        checkAv(avcodec_send_frame(m_av.audio, m_av.audioFrame), QStringLiteral("AAC 声音编码失败。"));
        drain(m_av.audio, m_av.audioStream);
        m_audioBuffered = 0;
    }

    void writePacket(AVPacket* packet, AVStream* stream, bool finalAudioPacket)
    {
        av_packet_rescale_ts(packet, stream == m_av.audioStream ? m_av.audio->time_base : m_av.video->time_base,
            stream->time_base);
        packet->stream_index = stream->index;
        if (finalAudioPacket) {
            require(stream == m_av.audioStream && packet->pts != AV_NOPTS_VALUE && packet->duration > 0,
                QStringLiteral("AAC 末帧时间戳无法核验，已拒绝成片。"));
            const auto encodedEnd = av_rescale_q(packet->pts + packet->duration, stream->time_base, AVRational{1, 48000});
            const auto padding = encodedEnd - m_audioSamples;
            require(padding >= 0 && padding <= m_av.audio->frame_size,
                QStringLiteral("AAC 末帧填充超出一个编码帧，已拒绝成片。"));
            require(padding == 0 || padding == m_audioTrailingPadding,
                QStringLiteral("AAC 末帧时间戳填充与编码参数不符：%1/%2 个采样。")
                    .arg(padding).arg(m_audioTrailingPadding));
            if (padding > 0) {
                const auto durationPadding = av_rescale_q(padding, AVRational{1, 48000}, stream->time_base);
                require(durationPadding > 0 && durationPadding < packet->duration,
                    QStringLiteral("AAC 末包无法按呈现时长精确裁去填充。"));
                packet->duration -= durationPadding;
                size_t sideDataSize = 0;
                auto* skip = av_packet_get_side_data(packet, AV_PKT_DATA_SKIP_SAMPLES, &sideDataSize);
                if (!skip) {
                    skip = av_packet_new_side_data(packet, AV_PKT_DATA_SKIP_SAMPLES, 10);
                    require(skip != nullptr, QStringLiteral("无法登记 AAC 末帧填充。"));
                    std::memset(skip, 0, 10); sideDataSize = 10;
                }
                require(sideDataSize == 10, QStringLiteral("AAC 跳采样回执长度异常。"));
                const auto existing = qFromLittleEndian<quint32>(skip + 4);
                require(existing <= quint32(padding), QStringLiteral("AAC 末帧已有填充大于计划边界。"));
                qToLittleEndian<quint32>(quint32(padding), skip + 4);
                skip[9] = 0;
            }
        }
        checkAv(av_interleaved_write_frame(m_av.format, packet), QStringLiteral("MP4 写入失败或超过磁盘空间上限。"));
        av_packet_unref(packet);
        if (m_av.format->pb && m_av.format->pb->error < 0)
            checkAv(m_av.format->pb->error, QStringLiteral("MP4 写入失败。"));
    }

    void drain(AVCodecContext* encoder, AVStream* stream, bool finalAudioPackets = false)
    {
        AVPacket* pending = finalAudioPackets ? av_packet_alloc() : nullptr;
        if (finalAudioPackets) require(pending != nullptr, QStringLiteral("无法分配 AAC 末帧复核缓冲。"));
        const auto finishPending = [&] {
            if (pending && pending->size > 0) writePacket(pending, stream, true);
            av_packet_free(&pending);
        };
        while (true) {
            checkActive();
            const int code = avcodec_receive_packet(encoder, m_av.packet);
            if (code == AVERROR(EAGAIN) || code == AVERROR_EOF) { finishPending(); return; }
            if (code < 0) { av_packet_free(&pending); checkAv(code, QStringLiteral("媒体编码器返回错误。")); }
            if (finalAudioPackets) {
                if (pending->size > 0) writePacket(pending, stream, false);
                av_packet_move_ref(pending, m_av.packet);
            } else writePacket(m_av.packet, stream, false);
        }
    }

    QString m_path;
    const SequenceExportPlan& m_plan;
    const std::atomic_bool& m_cancelled;
    const AVCodec* m_audioCodec = nullptr;
    AvResources m_av;
    std::array<std::array<float, audioFrameSamples>, 2> m_audioPlanes{};
    int m_audioBuffered = 0;
    qint64 m_audioSamples = 0, m_videoFrames = 0;
    int m_audioTrailingPadding = 0;
    bool m_keepOutput = false;
    bool m_master = false;
};

std::array<float, 2> sampleAt(const SequenceAudioBlock& block, qint64 offset, int channels)
{
    std::array<float, 2> sample{};
    for (int channel = 0; channel < channels; ++channel) {
        const auto value = std::bit_cast<float>(qFromLittleEndian<quint32>(block.pcm.constData() + offset * channels * 4 + channel * 4));
        require(std::isfinite(value), QStringLiteral("混音包含非有限声音采样。"));
        sample[channel] = value;
    }
    if (channels == 1) sample[1] = sample[0];
    return sample;
}

}

bool renderSequenceExport(const SequenceExportRequest& request, const QByteArray& requestBytes,
    const QString& taskDirectory, std::atomic_bool& cancelled, QJsonObject* receipt, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!receipt || !platform::isMediaTemporaryFile(QDir(taskDirectory).filePath("request.json"), "sequence-export")
        || !platform::isMediaTemporaryFile(QDir(taskDirectory).filePath("output.mp4"), "sequence-export", false))
        return fail(QStringLiteral("成片任务目录未通过归属检查。"));
    try {
        SequenceExportPlan plan;
        QString failure;
        if (!makeSequenceExportPlan(request.snapshot.sequence, request.options, &plan, &failure)) return fail(failure);
        require(!QFileInfo::exists(QDir(taskDirectory).filePath("output.mp4"))
            && !QFileInfo::exists(QDir(taskDirectory).filePath("output.mp4.part")), QStringLiteral("成片任务目标已存在，未覆盖。"));
        require(writeSequenceExportProgress(QDir(taskDirectory).filePath("progress.json"), 0, plan.outputFrameCount, cancelled),
            QStringLiteral("无法创建成片进度记录。"));

        // The media graphs need a shared flag, while the controller owns its lifetime.
        // This non-owning alias keeps cancellation effective during decoding as well as
        // between encoded frames without creating a second, disconnected flag.
        auto cancelledFlag = std::shared_ptr<std::atomic_bool>(&cancelled, [](std::atomic_bool*) {});
        SequenceMltVideoGraph video;
        SequenceMltAudioGraph audio;
        require(video.prepare(request.snapshot, cancelledFlag, &failure), failure);
        require(audio.prepare(request.snapshot, cancelledFlag, &failure), failure);
        require(video.frameCount() == plan.sourceFrameCount && audio.contentSamples() == plan.audioSampleCount,
            QStringLiteral("序列引擎的实际音画范围与导出计划不一致。"));

        SequenceFileWriter writer(QDir(taskDirectory).filePath("output.mp4.part"), plan, request.options,
            {request.snapshot.sequence.width, request.snapshot.sequence.height}, cancelled);
        const FrameTime audioClock(request.snapshot.sequence.frameRate);
        const FrameTime outputClock(plan.frameRate);
        const int sourceChannels = request.snapshot.sequence.channels;
        qint64 sourceSample = 0, sourceAudioFrame = -1;
        SequenceAudioBlock audioBlock;
        const auto consumeUntil = [&](qint64 endSample) {
            endSample = std::min(endSample, plan.audioSampleCount);
            while (sourceSample < endSample) {
                require(!cancelled.load(), QStringLiteral("成片生成已取消，未发布文件。"));
                if (sourceAudioFrame < 0 || sourceSample < audioBlock.firstSample
                    || sourceSample >= audioBlock.firstSample + audioBlock.sampleCount) {
                    sourceAudioFrame = audioClock.frameAtSample(sourceSample, 48000);
                    require(audio.readFrame(sourceAudioFrame, &audioBlock, &failure), failure);
                    require(sourceSample >= audioBlock.firstSample && sourceSample < audioBlock.firstSample + audioBlock.sampleCount,
                        QStringLiteral("声音帧的精确采样边界不连续。"));
                }
                const auto offset = sourceSample - audioBlock.firstSample;
                writer.writeAudio(sampleAt(audioBlock, offset, sourceChannels), sourceChannels);
                ++sourceSample;
            }
        };

        for (qint64 frame = 0; frame < plan.outputFrameCount; ++frame) {
            require(!cancelled.load(), QStringLiteral("成片生成已取消，未发布文件。"));
            SequenceVideoFrame picture;
            const auto sourceFrame = sequenceExportSourceFrame(plan, request.snapshot.sequence.frameRate, frame);
            require(sourceFrame >= 0 && video.readFrame(sourceFrame, &picture, &failure),
                failure.isEmpty() ? QStringLiteral("无法读取计划中的序列画面。") : failure);
            if (!request.options.visibleLabel.isEmpty()) {
                // 标识直接画入最终帧，独立于可关闭的图卡/字幕轨；所有输出帧均保留。
                QImage image(reinterpret_cast<uchar*>(picture.rgba64.data()), picture.width, picture.height,
                    picture.width * 8, QImage::Format_RGBA64);
                QPainter painter(&image); require(painter.isActive(), QStringLiteral("无法写入必需的画面来源提示。"));
                QFont font(QStringLiteral("Microsoft YaHei")); font.setPixelSize(std::max(12, picture.height / 30)); font.setBold(true);
                const int margin = std::max(2, picture.width / 60);
                // 保留完整文字；不能以截断必需标识的方式交付过小画面。
                while (font.pixelSize() > 8 && (QFontMetrics(font).horizontalAdvance(request.options.visibleLabel) > picture.width - margin * 4
                    || QFontMetrics(font).height() + margin * 3 > picture.height)) font.setPixelSize(font.pixelSize() - 1);
                painter.setFont(font); const QFontMetrics metrics(font);
                require(metrics.horizontalAdvance(request.options.visibleLabel) <= picture.width - margin * 4
                    && metrics.height() + margin * 3 <= picture.height, QStringLiteral("输出画面过小，无法完整呈现来源提示；请提高输出尺寸。"));
                const int height = metrics.height() + margin;
                const int width = metrics.horizontalAdvance(request.options.visibleLabel) + margin * 2;
                const int y = request.options.labelPosition == "bottom" ? picture.height - height - margin : margin;
                const QRect rect(margin, y, width, height);
                painter.fillRect(rect, QColor(0, 0, 0, 230)); painter.setPen(Qt::white);
                painter.drawText(rect, Qt::AlignCenter, request.options.visibleLabel); painter.end();
            }
            writer.writeVideo(picture, frame);
            const auto audioBoundary = outputClock.sampleAt(frame + 1, 48000);
            consumeUntil(audioBoundary);
            if ((frame + 1) % 8 == 0 || frame + 1 == plan.outputFrameCount) {
                require(writeSequenceExportProgress(QDir(taskDirectory).filePath("progress.json"), frame + 1, plan.outputFrameCount, cancelled),
                    QStringLiteral("无法更新成片进度记录。"));
            }
        }
        consumeUntil(plan.audioSampleCount);
        require(video.finish(&failure), failure);
        require(audio.finish(&failure), failure);
        writer.finish(plan.outputFrameCount, plan.audioSampleCount);
        require(!cancelled.load(), QStringLiteral("成片生成已取消，未发布文件。"));
        require(QFile::rename(QDir(taskDirectory).filePath("output.mp4.part"), QDir(taskDirectory).filePath("output.mp4")),
            QStringLiteral("无法提交完整成片暂存文件。"));
        writer.keepOutput();

        QFile file(QDir(taskDirectory).filePath("output.mp4"));
        require(platform::isMediaTemporaryFile(file.fileName(), "sequence-export") && file.open(QIODevice::ReadOnly),
            QStringLiteral("成片提交后无法重新读取。"));
        const auto byteCount = file.size();
        require(byteCount > 0 && byteCount <= maximumFileBytes, QStringLiteral("成片文件长度超出登记上限。"));
        QCryptographicHash hash(QCryptographicHash::Sha256);
        while (!file.atEnd()) {
            require(!cancelled.load(), QStringLiteral("成片摘要校验已取消。"));
            const auto chunk = file.read(1024 * 1024);
            require(!chunk.isEmpty(), QStringLiteral("成片摘要读取失败。"));
            hash.addData(chunk);
        }
        require(file.size() == byteCount && file.error() == QFileDevice::NoError, QStringLiteral("成片文件在校验期间发生变化。"));
        file.close();
        QJsonObject result{{"formatVersion", 1}, {"requestSha256", QString::fromLatin1(QCryptographicHash::hash(requestBytes, QCryptographicHash::Sha256).toHex())},
            {"fileSha256", QString::fromLatin1(hash.result().toHex())}, {"byteCount", byteCount},
            {"frameCount", plan.outputFrameCount}, {"width", plan.encodedSize.width()}, {"height", plan.encodedSize.height()},
            {"rateNumerator", plan.frameRate.numerator}, {"rateDenominator", plan.frameRate.denominator},
            {"audioSampleCount", plan.audioSampleCount}, {"audioSampleRate", 48000}, {"audioChannels", plan.outputAudioChannels},
            {"colorSpace", "bt709"}, {"container", sequenceExportContainer(plan.profile)},
            {"videoCodec", sequenceExportVideoCodec(plan.profile)}, {"audioCodec", sequenceExportAudioCodec(plan.profile)}};
        require(writeSequenceExportProgress(QDir(taskDirectory).filePath("progress.json"), plan.outputFrameCount, plan.outputFrameCount, cancelled),
            QStringLiteral("无法完成成片进度记录。"));
        *receipt = std::move(result);
        return true;
    } catch (const std::exception& exception) { return fail(QString::fromUtf8(exception.what())); }
}

} // namespace sceneforge::media
