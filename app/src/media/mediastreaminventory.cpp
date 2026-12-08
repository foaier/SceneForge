#include "mediastreaminventory.h"
#include "avprobeinput.h"
#include <algorithm>
extern "C" {
#include <libavcodec/avcodec.h>
}

namespace sceneforge::media {
bool inspectMediaStreams(const DecodedProbeRequest& request, const std::atomic_bool& cancelled,
    MediaStreamInventory* output, QString* error)
{
    if (error) error->clear();
    try {
        requireProbe(output != nullptr, QStringLiteral("缺少媒体流清单输出。"));
        AvProbeInput input(request, cancelled); input.open();
        const auto* format = input.context();
        requireProbe(format->nb_streams > 0 && format->nb_streams <= 256, QStringLiteral("媒体流数量超出 1–256 的检查范围。"));
        MediaStreamInventory result;
        result.sha256 = request.sha256; result.fileSize = request.fileSize;
        result.container = QString::fromUtf8(format->iformat->name); result.decoderId = probeRuntimeIdentity();
        for (unsigned i = 0; i < format->nb_streams; ++i) {
            input.checkStop(); const auto* stream = format->streams[i]; const auto* codec = stream->codecpar;
            MediaStreamHeader item; item.index = int(i);
            switch (codec->codec_type) {
            case AVMEDIA_TYPE_VIDEO: item.type = "video"; break;
            case AVMEDIA_TYPE_AUDIO: item.type = "audio"; break;
            case AVMEDIA_TYPE_SUBTITLE: item.type = "subtitle"; break;
            case AVMEDIA_TYPE_ATTACHMENT: item.type = "attachment"; break;
            case AVMEDIA_TYPE_DATA: item.type = "data"; break;
            default: item.type = "unknown"; break;
            }
            item.codec = QString::fromUtf8(avcodec_get_name(codec->codec_id));
            if (const auto* language = av_dict_get(stream->metadata, "language", nullptr, 0))
                item.language = QString::fromUtf8(language->value).left(64);
            item.decoderAvailable = avcodec_find_decoder(codec->codec_id) != nullptr;
            item.attachedPicture = (stream->disposition & AV_DISPOSITION_ATTACHED_PIC) != 0;
            item.width = std::max(0, codec->width); item.height = std::max(0, codec->height);
            item.sampleRate = std::max(0, codec->sample_rate); item.channels = std::max(0, codec->ch_layout.nb_channels);
            if (stream->time_base.num > 0 && stream->time_base.den > 0) {
                item.timeBaseNumerator = stream->time_base.num; item.timeBaseDenominator = stream->time_base.den;
                if (stream->duration >= 0 && stream->duration <= (qint64(1) << 52)) item.durationTicks = stream->duration;
            }
            result.streams.append(item);
        }
        input.verifyFile(); input.checkStop(); result.revisionId = mediaStreamInventoryRevision(result);
        return readMediaStreamInventory(mediaStreamInventoryJson(result), output, error);
    } catch (const std::exception& exception) {
        if (error) *error = QString::fromUtf8(exception.what());
        return false;
    }
}
} // 命名空间 sceneforge::media
