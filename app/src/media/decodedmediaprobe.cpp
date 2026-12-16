#include "decodedmediaprobe.h"
#include "avprobeframefacts.h"
#include "avprobeinput.h"
#include "avdecodedframes.h"
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace sceneforge::media {
namespace {
struct Decoder final {
    AVCodecContext* context = nullptr;
    AVFrame* frame = av_frame_alloc();
    AVPacket* packet = av_packet_alloc();
    ~Decoder() { av_frame_free(&frame); av_packet_free(&packet); avcodec_free_context(&context); }
};
}
bool probeDecodedMedia(const DecodedProbeRequest& request, const std::atomic_bool& cancelled,
    DecodedStreamProbe* output, QString* error, const std::function<void(qint64)>& progress)
{
    return decodeMediaFrames(request, cancelled, output, error, progress, {});
}
bool decodeMediaFrames(const DecodedProbeRequest& request, const std::atomic_bool& cancelled,
    DecodedStreamProbe* output, QString* error, const std::function<void(qint64)>& progress,
    const AvDecodedFrameVisitor& visitor)
{
    if (error) error->clear();
    try {
        requireProbe(output != nullptr, QStringLiteral("缺少媒体探测输出。"));
        AvProbeInput input(request, cancelled); input.open();
        auto* format = input.context();
        requireProbe(static_cast<unsigned>(request.streamIndex) < format->nb_streams, QStringLiteral("选定媒体流不存在。"));
        auto* stream = format->streams[request.streamIndex]; const auto* parameters = stream->codecpar;
        requireProbe(parameters->codec_type == AVMEDIA_TYPE_VIDEO || parameters->codec_type == AVMEDIA_TYPE_AUDIO,
            QStringLiteral("选定流不是声音或视频。"));
        requireProbe(!(stream->disposition & AV_DISPOSITION_ATTACHED_PIC), QStringLiteral("封面图不能作为实际视频流。"));
        const auto* implementation = avcodec_find_decoder(parameters->codec_id);
        requireProbe(implementation != nullptr, QStringLiteral("当前运行库没有该格式的解码器。"));
        Decoder decoder; decoder.context = avcodec_alloc_context3(implementation);
        requireProbe(decoder.context && decoder.frame && decoder.packet, QStringLiteral("无法分配解码资源。"));
        checkProbeCode(avcodec_parameters_to_context(decoder.context, parameters), QStringLiteral("无法初始化媒体流"));
        if (request.trimAudioPadding) {
            requireProbe(parameters->codec_type == AVMEDIA_TYPE_AUDIO,
                QStringLiteral("仅可为声音流请求容器填充核验。"));
            decoder.context->flags2 |= AV_CODEC_FLAG2_SKIP_MANUAL;
        }
        decoder.context->pkt_timebase = stream->time_base;
        decoder.context->thread_count = 2;
        decoder.context->max_pixels = 8192LL * 4320;
        decoder.context->err_recognition = AV_EF_EXPLODE | AV_EF_CAREFUL;
        checkProbeCode(avcodec_open2(decoder.context, implementation, nullptr), QStringLiteral("无法打开解码器"));
        DecodedStreamProbe result;
        result.sha256 = request.sha256; result.fileSize = request.fileSize; result.streamIndex = request.streamIndex;
        result.mediaType = parameters->codec_type == AVMEDIA_TYPE_VIDEO ? "video" : "audio";
        result.decoderId = probeRuntimeIdentity();
        result.attributes = {{"codec", QString::fromUtf8(implementation->name)}, {"decoderThreads", 2},
            {"container", QString::fromUtf8(format->iformat->name)}};
        if (const auto* entry = av_dict_get(format->metadata, "sceneforge_provenance", nullptr, 0)) {
            const QByteArray metadata(entry->value);
            requireProbe(metadata.size() <= 65536, QStringLiteral("文件内来源标识超过可读取上限。"));
            result.attributes.insert("sceneForgeProvenance", QString::fromUtf8(metadata));
        }
        if (const auto* profile = avcodec_profile_name(parameters->codec_id, parameters->profile))
            result.attributes.insert("codecProfile", QString::fromUtf8(profile));
        AvProbeFrameFacts facts(stream, &result, request.trimAudioPadding);
        const auto receive = [&] {
            while (true) {
                input.checkStop();
                const int code = avcodec_receive_frame(decoder.context, decoder.frame);
                if (code == AVERROR(EAGAIN) || code == AVERROR_EOF) return;
                checkProbeCode(code, QStringLiteral("媒体帧解码失败"));
                facts.append(decoder.frame);
                if (visitor) visitor(decoder.frame, result);
                av_frame_unref(decoder.frame);
                if (progress) progress(result.frameCount);
                input.checkStop();
            }
        };
        qint64 packetCount = 0;
        while (true) {
            input.checkStop(); const int code = av_read_frame(format, decoder.packet);
            if (code == AVERROR_EOF) break;
            checkProbeCode(code, QStringLiteral("媒体包读取失败"));
            requireProbe(++packetCount <= 10000000, QStringLiteral("媒体包数量超过资源上限。"));
            if (decoder.packet->stream_index == request.streamIndex) {
                requireProbe(!(decoder.packet->flags & AV_PKT_FLAG_CORRUPT), QStringLiteral("选定流包含损坏媒体包。"));
                checkProbeCode(avcodec_send_packet(decoder.context, decoder.packet), QStringLiteral("无法提交解码媒体包"));
                receive();
            }
            av_packet_unref(decoder.packet);
        }
        checkProbeCode(avcodec_send_packet(decoder.context, nullptr), QStringLiteral("无法读完解码缓冲区"));
        receive(); facts.finish(); input.verifyFile(); input.checkStop();
        result.revisionId = decodedProbeRevision(result); *output = std::move(result); return true;
    } catch (const std::exception& exception) {
        if (error) *error = QString::fromUtf8(exception.what());
        return false;
    }
}
} // 命名空间 sceneforge::media
