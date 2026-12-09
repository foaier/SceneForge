#include "decodedframeextract.h"
#include "avdecodedframes.h"
#include "avprobeinput.h"
#include <QCryptographicHash>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <algorithm>
#include <vector>
extern "C" {
#include <libavcodec/avcodec.h>
#include <libavutil/imgutils.h>
#include <libswscale/swscale.h>
}

namespace sceneforge::media {
namespace {
class PngWriter final {
public:
    PngWriter(const QString& path, qint64 maximumBytes, const std::atomic_bool& cancelled)
        : m_path(path), m_file(path), m_maximumBytes(maximumBytes), m_cancelled(cancelled) {}
    ~PngWriter() { m_file.close(); if (m_owned) QFile::remove(m_path); avcodec_free_context(&m_encoder); av_packet_free(&m_packet); }
    void open(int width, int height)
    {
        requireProbe(m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly), QStringLiteral("无法建立独占画面暂存文件。"));
        m_owned = true;
        const auto* codec = avcodec_find_encoder(AV_CODEC_ID_PNG);
        requireProbe(codec, QStringLiteral("当前运行库没有 PNG 编码器。"));
        m_encoder = avcodec_alloc_context3(codec); m_packet = av_packet_alloc();
        requireProbe(m_encoder && m_packet, QStringLiteral("画面编码资源不足。"));
        m_encoder->width = width; m_encoder->height = height; m_encoder->pix_fmt = AV_PIX_FMT_RGBA;
        m_encoder->time_base = {1, 1}; m_encoder->thread_count = 1;
        checkProbeCode(avcodec_open2(m_encoder, codec, nullptr), QStringLiteral("无法打开 PNG 编码器"));
    }
    void append(const AVFrame* source)
    {
        checkProbeCode(avcodec_send_frame(m_encoder, source), QStringLiteral("无法编码 PNG 画面"));
        receive();
        checkProbeCode(avcodec_send_frame(m_encoder, nullptr), QStringLiteral("无法完成 PNG 编码"));
        receive();
        requireProbe(m_file.flush(), QStringLiteral("PNG 暂存文件刷新失败。"));
    }
    qint64 size() const { return m_file.size(); }
    QString sha256() const { return QString::fromLatin1(m_hash.result().toHex()); }
    void publish(const QString& destination)
    {
        m_file.close();
        requireProbe(m_file.rename(destination), QStringLiteral("PNG 目标已存在或无法发布。"));
        m_owned = false;
    }
private:
    void receive()
    {
        while (true) {
            requireProbe(!m_cancelled.load(), QStringLiteral("画面提取已取消，未保留部分结果。"));
            const int code = avcodec_receive_packet(m_encoder, m_packet);
            if (code == AVERROR(EAGAIN) || code == AVERROR_EOF) return;
            checkProbeCode(code, QStringLiteral("PNG 编码失败"));
            requireProbe(m_packet->size >= 0 && m_file.size() <= m_maximumBytes - m_packet->size,
                QStringLiteral("PNG 输出超出空间限额。"));
            requireProbe(m_file.write(reinterpret_cast<const char*>(m_packet->data), m_packet->size) == m_packet->size,
                QStringLiteral("PNG 输出写入失败。"));
            m_hash.addData(QByteArrayView(reinterpret_cast<const char*>(m_packet->data), m_packet->size));
            av_packet_unref(m_packet);
        }
    }
    QString m_path; QFile m_file; qint64 m_maximumBytes; const std::atomic_bool& m_cancelled;
    bool m_owned = false; AVCodecContext* m_encoder = nullptr; AVPacket* m_packet = nullptr;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
};
}
bool writeDecodedFramePng(const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
    qint64 frameIndex, const QString& outputPath, qint64 maximumBytes, const std::atomic_bool& cancelled,
    DecodedFrameResult* output, QString* error, const std::function<void(qint64)>& progress)
{
    if (error) error->clear();
    try {
        DecodedStreamProbe checked;
        requireProbe(output && readDecodedProbe(decodedProbeJson(expected), &checked, error), QStringLiteral("画面提取缺少有效的实际探测基线。"));
        requireProbe(expected.mediaType == "video" && expected.frameCount > 0 && frameIndex >= 0 && frameIndex < expected.frameCount
            && request.sha256 == expected.sha256 && request.fileSize == expected.fileSize && request.streamIndex == expected.streamIndex
            && maximumBytes >= 4096 && maximumBytes <= 512LL * 1024 * 1024, QStringLiteral("画面提取范围或来源基线无效。"));
        const QFileInfo destination(outputPath); const auto directory = destination.dir();
        requireProbe(destination.isAbsolute() && !destination.exists() && !destination.isSymLink() && !destination.isJunction()
            && directory.exists() && directory.absolutePath().compare(directory.canonicalPath(), Qt::CaseInsensitive) == 0,
            QStringLiteral("画面提取目标须为独占目录中的新文件。"));
        PngWriter writer(outputPath + ".part", maximumBytes, cancelled);
        DecodedStreamProbe actual; bool captured = false; SwsContext* scaler = nullptr; AVFrame* rgba = nullptr;
        const auto decoded = decodeMediaFrames(request, cancelled, &actual, error, progress,
            [&](const AVFrame* frame, const DecodedStreamProbe& facts) {
                if (facts.frameCount - 1 != frameIndex) return;
                requireProbe(!captured && frame->width == expected.width && frame->height == expected.height,
                    QStringLiteral("目标帧尺寸与探测基线不同。"));
                scaler = sws_getContext(frame->width, frame->height, static_cast<AVPixelFormat>(frame->format),
                    frame->width, frame->height, AV_PIX_FMT_RGBA, SWS_BILINEAR, nullptr, nullptr, nullptr);
                rgba = av_frame_alloc(); requireProbe(scaler && rgba, QStringLiteral("无法建立画面格式转换。"));
                rgba->format = AV_PIX_FMT_RGBA; rgba->width = frame->width; rgba->height = frame->height;
                checkProbeCode(av_frame_get_buffer(rgba, 32), QStringLiteral("无法分配目标画面"));
                checkProbeCode(av_frame_make_writable(rgba), QStringLiteral("目标画面不可写"));
                requireProbe(sws_scale(scaler, frame->data, frame->linesize, 0, frame->height, rgba->data, rgba->linesize) == frame->height,
                    QStringLiteral("画面格式转换未完成。"));
                writer.open(rgba->width, rgba->height); writer.append(rgba); captured = true;
            });
        sws_freeContext(scaler); av_frame_free(&rgba);
        requireProbe(decoded && captured && actual.revisionId == expected.revisionId,
            QStringLiteral("目标画面未完整解码或原件修订已变化。"));
        requireProbe(writer.size() > 0 && writer.size() <= maximumBytes, QStringLiteral("PNG 输出长度无效。"));
        const DecodedFrameResult result{actual, frameIndex, expected.width, expected.height, writer.sha256(), writer.size()};
        writer.publish(outputPath); *output = result; return true;
    } catch (const std::exception& exception) {
        if (error) *error = QString::fromUtf8(exception.what());
        return false;
    }
}
} // namespace sceneforge::media
