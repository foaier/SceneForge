#include "decodedwavecache.h"
#include "avdecodedframes.h"
#include "avprobeinput.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QtEndian>
#include <bit>
#include <cmath>
#include <vector>
extern "C" {
#include <libswresample/swresample.h>
}

namespace sceneforge::media {
namespace {
QByteArray waveHeader(const DecodedStreamProbe& expected)
{
    const auto byteCount = static_cast<quint32>(expected.sampleCount * expected.channels * 4);
    QByteArray header(44, '\0'); header.replace(0, 4, "RIFF");
    qToLittleEndian<quint32>(byteCount + 36, header.data() + 4); header.replace(8, 8, "WAVEfmt ");
    qToLittleEndian<quint32>(16, header.data() + 16); qToLittleEndian<quint16>(3, header.data() + 20);
    qToLittleEndian<quint16>(expected.channels, header.data() + 22); qToLittleEndian<quint32>(expected.sampleRate, header.data() + 24);
    qToLittleEndian<quint32>(expected.sampleRate * expected.channels * 4, header.data() + 28);
    qToLittleEndian<quint16>(expected.channels * 4, header.data() + 32); qToLittleEndian<quint16>(32, header.data() + 34);
    header.replace(36, 4, "data"); qToLittleEndian<quint32>(byteCount, header.data() + 40); return header;
}
class WaveWriter final {
public:
    explicit WaveWriter(const QString& path) : m_path(path), m_file(path) {}
    ~WaveWriter() { m_file.close(); if (m_owned) QFile::remove(m_path); swr_free(&m_conversion); }
    void open(const DecodedStreamProbe& expected)
    {
        requireProbe(m_file.open(QIODevice::WriteOnly | QIODevice::NewOnly), QStringLiteral("声音缓存暂存文件已存在或无法创建。"));
        m_owned = true; const auto header = waveHeader(expected); appendBytes(header.constData(), header.size());
    }
    void append(const AVFrame* frame, const DecodedStreamProbe& expected)
    {
        if (!m_conversion) {
            // 不设默认声道、不进行混合；输入与输出使用相同的实际布局。
            AVChannelLayout layout{};
            checkProbeCode(av_channel_layout_copy(&layout, &frame->ch_layout), QStringLiteral("声音缓存布局复制失败"));
            const int allocated = swr_alloc_set_opts2(&m_conversion, &layout, AV_SAMPLE_FMT_FLT, frame->sample_rate,
                &layout, static_cast<AVSampleFormat>(frame->format), frame->sample_rate, 0, nullptr);
            av_channel_layout_uninit(&layout);
            checkProbeCode(allocated, QStringLiteral("无法建立采样格式转换"));
            checkProbeCode(swr_init(m_conversion), QStringLiteral("无法初始化采样格式转换"));
        }
        requireProbe(m_samples <= expected.sampleCount - frame->nb_samples, QStringLiteral("实际采样数超出已核验范围。"));
        std::vector<float> samples(static_cast<size_t>(frame->nb_samples) * expected.channels);
        auto* bytes = reinterpret_cast<uint8_t*>(samples.data());
        const uint8_t* planes[2]{frame->extended_data[0], nullptr};
        if (av_sample_fmt_is_planar(static_cast<AVSampleFormat>(frame->format)) && expected.channels == 2)
            planes[1] = frame->extended_data[1];
        const int count = swr_convert(m_conversion, &bytes, frame->nb_samples, planes, frame->nb_samples);
        checkProbeCode(count, QStringLiteral("声音采样格式转换失败"));
        requireProbe(count == frame->nb_samples && swr_get_delay(m_conversion, frame->sample_rate) == 0,
            QStringLiteral("仅格式转换出现采样增减或延迟，未采用缓存。"));
        for (const float value : samples) requireProbe(std::isfinite(value), QStringLiteral("声音解码含非有限采样，未采用缓存。"));
        appendBytes(reinterpret_cast<const char*>(samples.data()), static_cast<qint64>(samples.size() * sizeof(float)));
        m_samples += count;
    }
    void publish(const QString& destination, qint64 expectedSamples)
    {
        requireProbe(m_samples == expectedSamples && m_file.flush(), QStringLiteral("声音缓存未完整写入。"));
        m_file.close();
        requireProbe(m_file.rename(destination), QStringLiteral("声音缓存目标已存在或无法发布。"));
        m_owned = false;
    }
    QString sha256() { return QString::fromLatin1(m_hash.result().toHex()); }
private:
    void appendBytes(const char* bytes, qint64 count)
    {
        requireProbe(m_file.write(bytes, count) == count, QStringLiteral("声音缓存写入失败或磁盘空间不足。"));
        m_hash.addData(QByteArrayView(bytes, count));
    }
    QString m_path;
    QFile m_file;
    bool m_owned = false;
    qint64 m_samples = 0;
    SwrContext* m_conversion = nullptr;
    QCryptographicHash m_hash{QCryptographicHash::Sha256};
};
}
bool writeDecodedWaveCache(const DecodedProbeRequest& request, const DecodedStreamProbe& expected,
    const QString& outputPath, qint64 maximumBytes, const std::atomic_bool& cancelled,
    DecodedWaveResult* output, QString* error, const std::function<void(qint64)>& progress)
{
    static_assert(std::endian::native == std::endian::little);
    if (error) error->clear();
    try {
        DecodedStreamProbe checked; QString invalid;
        requireProbe(output && readDecodedProbe(decodedProbeJson(expected), &checked, &invalid), QStringLiteral("声音缓存缺少有效的实际探测基线。"));
        requireProbe(expected.mediaType == "audio" && expected.timestampsKnown && expected.continuous && expected.endKnown
            && expected.sampleRate <= 96000 && expected.channels <= 2 && request.sha256 == expected.sha256
            && request.fileSize == expected.fileSize && request.streamIndex == expected.streamIndex,
            QStringLiteral("声音缓存仅支持已核验的连续单/双声道采样范围。"));
        const qint64 bytes = 44 + expected.sampleCount * expected.channels * 4;
        requireProbe(maximumBytes > 44 && maximumBytes <= 1024LL * 1024 * 1024 && bytes <= maximumBytes,
            QStringLiteral("声音缓存超出本次临时空间限额。"));
        const QFileInfo destination(outputPath); const auto directory = destination.dir();
        requireProbe(destination.isAbsolute() && !destination.exists() && !destination.isSymLink() && !destination.isJunction()
            && !QDir::fromNativeSeparators(outputPath).startsWith("//")
            && directory.exists() && directory.absolutePath().compare(directory.canonicalPath(), Qt::CaseInsensitive) == 0,
            QStringLiteral("声音缓存目标须为本机独占目录中的新文件。"));
        requireProbe(!cancelled.load(), QStringLiteral("声音缓存生成已取消。"));
        WaveWriter writer(outputPath + ".part"); writer.open(expected); DecodedStreamProbe actual;
        const bool decoded = decodeMediaFrames(request, cancelled, &actual, error, progress,
            [&](const AVFrame* frame, const DecodedStreamProbe& facts) {
                requireProbe(facts.mediaType == "audio" && facts.sampleRate == expected.sampleRate && facts.channels == expected.channels,
                    QStringLiteral("实际声音格式与探测基线不同。"));
                writer.append(frame, expected);
            });
        if (!decoded) return false;
        requireProbe(actual.revisionId == expected.revisionId, QStringLiteral("实际声音探测修订已改变，未采用缓存。"));
        requireProbe(!cancelled.load(), QStringLiteral("声音缓存生成已取消。"));
        DecodedWaveResult result{actual, writer.sha256(), bytes};
        writer.publish(outputPath, expected.sampleCount); *output = std::move(result); return true;
    } catch (const std::exception& exception) {
        if (error) *error = QString::fromUtf8(exception.what());
        return false;
    }
}
} // 命名空间 sceneforge::media
