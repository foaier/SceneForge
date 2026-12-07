#include "compressedaudiodecode.h"
#include "probechecks.h"

#include <QDir>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QTemporaryFile>
#include <QtEndian>

extern "C" {
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libswresample/swresample.h>
}

#include <bit>
#include <cmath>
#include <vector>

namespace sceneforge::probe {
namespace {

struct Decoder {
    AVFormatContext *input = nullptr;
    AVCodecContext *codec = nullptr;
    SwrContext *resampler = nullptr;
    AVPacket *packet = av_packet_alloc();
    AVFrame *frame = av_frame_alloc();
    AVChannelLayout initialLayout{};
    ~Decoder()
    {
        av_frame_free(&frame);
        av_packet_free(&packet);
        swr_free(&resampler);
        avcodec_free_context(&codec);
        avformat_close_input(&input);
        av_channel_layout_uninit(&initialLayout);
    }
};

void checked(int code, const char *operation)
{
    if (code >= 0) return;
    char error[AV_ERROR_MAX_STRING_SIZE]{};
    av_strerror(code, error, sizeof(error));
    throw std::runtime_error(std::string(operation) + ": " + error);
}

QByteArray header(quint32 bytes)
{
    QByteArray data(44, '\0');
    data.replace(0, 4, "RIFF");
    qToLittleEndian<quint32>(bytes + 36, data.data() + 4);
    data.replace(8, 8, "WAVEfmt ");
    qToLittleEndian<quint32>(16, data.data() + 16);
    qToLittleEndian<quint16>(3, data.data() + 20);
    qToLittleEndian<quint16>(2, data.data() + 22);
    qToLittleEndian<quint32>(48000, data.data() + 24);
    qToLittleEndian<quint32>(48000 * 8, data.data() + 28);
    qToLittleEndian<quint16>(8, data.data() + 32);
    qToLittleEndian<quint16>(32, data.data() + 34);
    data.replace(36, 4, "data");
    qToLittleEndian<quint32>(bytes, data.data() + 40);
    return data;
}

} // 匿名命名空间

qint64 decodeCompressedAudio(const QString &source, const QString &destination,
                             const std::atomic_bool &cancelled,
                             const std::function<void(qint64)> &progress)
{
    static_assert(std::endian::native == std::endian::little);
    QElapsedTimer timer;
    timer.start();
    const auto checkStop = [&] {
        require(!cancelled.load(), "compressed audio decode cancelled");
        require(timer.elapsed() < 30000, "compressed audio decode timed out");
    };
    checkStop();
    require(QFileInfo(source).isFile() && QFileInfo(source).size() <= 16 * 1024 * 1024,
            "compressed source missing or over prototype limit");
    require(!QFileInfo::exists(destination), "refuse existing normalized audio");
    Decoder decoder;
    require(decoder.packet && decoder.frame, "audio decode allocation failed");
    checked(avformat_open_input(&decoder.input, QFileInfo(source).absoluteFilePath().toUtf8().constData(),
                                nullptr, nullptr), "open compressed audio");
    checked(avformat_find_stream_info(decoder.input, nullptr), "inspect compressed audio");
    require(decoder.input->nb_streams == 1, "explicit single audio stream required");
    AVStream *stream = decoder.input->streams[0];
    const AVCodecParameters *parameters = stream->codecpar;
    require(parameters->codec_type == AVMEDIA_TYPE_AUDIO
                && (parameters->codec_id == AV_CODEC_ID_MP3 || parameters->codec_id == AV_CODEC_ID_AAC)
                && (parameters->ch_layout.nb_channels == 1 || parameters->ch_layout.nb_channels == 2)
                && parameters->sample_rate >= 8000 && parameters->sample_rate <= 96000,
            "unsupported compressed audio codec/rate/channels");
    const AVCodec *implementation = avcodec_find_decoder(parameters->codec_id);
    require(implementation != nullptr, "audio decoder unavailable");
    decoder.codec = avcodec_alloc_context3(implementation);
    require(decoder.codec != nullptr, "audio codec allocation failed");
    checked(avcodec_parameters_to_context(decoder.codec, parameters), "copy audio format");
    decoder.codec->pkt_timebase = stream->time_base;
    decoder.codec->thread_count = 1;
    decoder.codec->err_recognition = AV_EF_EXPLODE;
    checked(avcodec_open2(decoder.codec, implementation, nullptr), "initialize audio decoder");
    const int initialRate = decoder.codec->sample_rate;
    const auto initialFormat = decoder.codec->sample_fmt;
    checked(av_channel_layout_copy(&decoder.initialLayout, &decoder.codec->ch_layout), "remember initial audio layout");
    AVChannelLayout stereo = AV_CHANNEL_LAYOUT_STEREO;
    checked(swr_alloc_set_opts2(&decoder.resampler, &stereo, AV_SAMPLE_FMT_FLT, 48000,
                                &decoder.codec->ch_layout, decoder.codec->sample_fmt,
                                decoder.codec->sample_rate, 0, nullptr), "allocate audio conversion");
    checked(swr_init(decoder.resampler), "initialize audio conversion");
    QTemporaryFile output(QFileInfo(destination).dir().filePath(".audio-normalization-XXXXXX"));
    require(output.open() && output.write(header(0)) == 44, "create private audio output");
    qint64 samples = 0;
    qint64 expectedTimestamp = AV_NOPTS_VALUE;
    const auto convert = [&](const std::uint8_t **input, int count) {
        const int capacity = swr_get_out_samples(decoder.resampler, count);
        if (capacity == 0 && count == 0) return 0;
        require(capacity > 0 && capacity <= 32768, "audio conversion buffer outside bound");
        std::vector<float> values(static_cast<std::size_t>(capacity) * 2);
        auto *bytes = reinterpret_cast<std::uint8_t *>(values.data());
        const int received = swr_convert(decoder.resampler, &bytes, capacity, input, count);
        checked(received, "convert compressed audio");
        require(samples + received <= 60 * 48000, "normalized audio exceeds 60 second probe bound");
        for (int index = 0; index < received * 2; ++index)
            require(std::isfinite(values[index]), "nonfinite decoded audio");
        require(output.write(reinterpret_cast<const char *>(values.data()), received * 8) == received * 8,
                "write normalized audio failed");
        samples += received;
        if (progress) progress(samples);
        checkStop();
        return received;
    };
    const auto receive = [&] {
        while (true) {
            checkStop();
            const int code = avcodec_receive_frame(decoder.codec, decoder.frame);
            if (code == AVERROR(EAGAIN) || code == AVERROR_EOF) return;
            checked(code, "decode audio frame");
            const AVFrame *frame = decoder.frame;
            require(frame->sample_rate == initialRate
                        && frame->format == initialFormat
                        && av_channel_layout_compare(&frame->ch_layout, &decoder.initialLayout) == 0
                        && frame->nb_samples > 0 && frame->nb_samples <= 16384
                        && !(frame->flags & AV_FRAME_FLAG_CORRUPT) && frame->decode_error_flags == 0,
                    "decoded audio changed format or is corrupt");
            require(frame->best_effort_timestamp != AV_NOPTS_VALUE, "audio timestamps unknown");
            const auto timestamp = av_rescale_q(frame->best_effort_timestamp, stream->time_base,
                                                AVRational{1, frame->sample_rate});
            require(expectedTimestamp == AV_NOPTS_VALUE || std::abs(timestamp - expectedTimestamp) <= 1,
                    "audio timestamp gap or overlap");
            expectedTimestamp = timestamp + frame->nb_samples;
            const std::uint8_t *planes[2]{frame->extended_data[0], nullptr};
            if (av_sample_fmt_is_planar(initialFormat) && decoder.initialLayout.nb_channels == 2)
                planes[1] = frame->extended_data[1];
            convert(planes, frame->nb_samples);
            av_frame_unref(decoder.frame);
        }
    };
    while (true) {
        checkStop();
        const int code = av_read_frame(decoder.input, decoder.packet);
        if (code == AVERROR_EOF) break;
        checked(code, "read audio packet");
        require(decoder.packet->stream_index == 0 && !(decoder.packet->flags & AV_PKT_FLAG_CORRUPT),
                "unexpected or corrupt audio packet");
        checked(avcodec_send_packet(decoder.codec, decoder.packet), "submit audio packet");
        av_packet_unref(decoder.packet);
        receive();
    }
    checked(avcodec_send_packet(decoder.codec, nullptr), "flush audio decoder");
    receive();
    while (convert(nullptr, 0) > 0) {}
    checkStop();
    require(samples > 0 && output.seek(0) && output.write(header(static_cast<quint32>(samples * 8))) == 44
                && output.flush(), "finalize normalized audio");
    output.close();
    // QFile::rename 拒绝已有目标，发布前的检查不能代替这一步的无覆盖语义。
    require(output.rename(destination), "publish normalized audio failed or target appeared");
    output.setAutoRemove(false);
    return samples;
}

} // 命名空间 sceneforge::probe
