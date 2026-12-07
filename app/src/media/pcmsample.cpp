#include "pcmsample.h"
#include <QFile>
#include <algorithm>

namespace sceneforge::media {
WaveAudioInfo devicePcmFormat(const WaveAudioInfo& input)
{
    auto result = input;
    if (input.bitsPerSample > 16 || input.floatingPoint) {
        result.bitsPerSample = 16; result.frameBytes = input.channels * 2;
        result.dataOffset = 0; result.dataBytes = input.frameCount * result.frameBytes;
        result.floatingPoint = false; result.validBitsPerSample = 0;
    }
    return result;
}
bool convertDevicePcm(const QByteArray& source, const WaveAudioInfo& format, QByteArray* output,
    PcmConversionStats* stats, QString* error, const std::atomic_bool* cancelled)
{
    output->clear();
    if (cancelled && cancelled->load()) return false;
    if (!supportedPcmFormat(format) || source.isEmpty() || source.size() > 32LL * 1024 * 1024 || source.size() % format.frameBytes) {
        *error = QStringLiteral("试听采样格式或片段长度无效。"); return false;
    }
    const auto samples = source.size() / (format.bitsPerSample / 8);
    const bool convert = format.bitsPerSample > 16 || format.floatingPoint;
    if (!convert && !format.validBitsPerSample) { *output = source; return true; }
    if (convert) output->resize(samples * 2);
    for (qsizetype index = 0; index < samples; ++index) {
        if (index % 16384 == 0 && cancelled && cancelled->load()) { output->clear(); return false; }
        double value = 0;
        if (!decodePcmSample(source.constData() + index * (format.bitsPerSample / 8), format, &value)) {
            output->clear(); *error = QStringLiteral("音频含非有限浮点采样或非零的未使用位，试听已停止。"); return false;
        }
        if (convert) {
            stats->clippedSamples += value < -1 || value > 32767.0 / 32768.0;
            // 先限幅再转换整数，浮点录音的大幅度值不能触发 llround 溢出。
            const auto encoded = qint16(std::llround(std::clamp(value, -1.0, 32767.0 / 32768.0) * 32768));
            qToLittleEndian<qint16>(encoded, output->data() + index * 2);
        }
    }
    if (!convert) *output = source;
    if (cancelled && cancelled->load()) { output->clear(); return false; }
    return true;
}
QString pcmConversionWarning(const WaveAudioInfo& format, const PcmConversionStats& stats)
{
    if (format.bitsPerSample <= 16 && !format.floatingPoint) return {};
    auto text = QStringLiteral(" 高位深原件保留；设备试听转换为 16 位。");
    if (stats.clippedSamples) text += QStringLiteral(" 本次输出转换有 %1 个样本超出 16 位范围并被限幅；该统计不表示已播放全部内容，请降低声音增益后复核混音。").arg(stats.clippedSamples);
    return text;
}
bool validateWaveSamples(const QString& path, const WaveAudioInfo& format, const std::atomic_bool& cancelled, QString* error)
{
    if (cancelled.load()) return false;
    if (!supportedPcmFormat(format)) { *error = QStringLiteral("WAV 采样布局无效。"); return false; }
    if (!format.floatingPoint && !format.validBitsPerSample) return true;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(format.dataOffset)) { *error = QStringLiteral("无法检查 WAV 采样数据。"); return false; }
    qint64 remaining = format.dataBytes;
    while (remaining) {
        if (cancelled.load()) return false;
        const auto count = std::min(remaining, qint64(16384) * format.frameBytes);
        const auto bytes = file.read(count);
        if (bytes.size() != count) { *error = QStringLiteral("WAV 采样数据读取不完整。"); return false; }
        for (qsizetype offset = 0; offset < bytes.size(); offset += format.bitsPerSample / 8) {
            double value = 0;
            if (!decodePcmSample(bytes.constData() + offset, format, &value)) {
                *error = QStringLiteral("WAV 含非有限浮点采样或非零的未使用位，未采用该录音。"); return false;
            }
        }
        remaining -= count;
    }
    return !cancelled.load();
}
} // 命名空间 sceneforge::media
