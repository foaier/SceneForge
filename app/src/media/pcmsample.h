#pragma once
#include "waveaudio.h"
#include <QtEndian>
#include <atomic>
#include <bit>
#include <cmath>

namespace sceneforge::media {
inline bool supportedPcmFormat(const WaveAudioInfo& f)
{
    return (f.channels == 1 || f.channels == 2) && f.sampleRate >= 8000 && f.sampleRate <= 96000
        && (f.bitsPerSample == 8 || f.bitsPerSample == 16 || f.bitsPerSample == 24 || f.bitsPerSample == 32)
        && f.frameBytes == f.channels * f.bitsPerSample / 8
        && f.validBitsPerSample >= 0 && f.validBitsPerSample < f.bitsPerSample
        && (!f.floatingPoint || (f.bitsPerSample == 32 && f.validBitsPerSample == 0));
}
// 整数采样在双精度中精确表示；浮点保留超出满幅的余量，直到最终输出才限幅。
inline bool decodePcmSample(const char* bytes, const WaveAudioInfo& format, double* value)
{
    if (format.floatingPoint) {
        *value = std::bit_cast<float>(qFromLittleEndian<quint32>(bytes));
        return std::isfinite(*value);
    }
    quint32 raw = 0;
    for (int byte = 0; byte < format.bitsPerSample / 8; ++byte)
        raw |= quint32(static_cast<unsigned char>(bytes[byte])) << (byte * 8);
    if (format.validBitsPerSample && (raw & ((quint64(1) << (format.bitsPerSample - format.validBitsPerSample)) - 1))) return false;
    if (format.bitsPerSample == 8) *value = (int(raw) - 128) / 128.0;
    else {
        const auto half = quint64(1) << (format.bitsPerSample - 1);
        const qint64 signedValue = raw >= half ? qint64(raw) - qint64(half * 2) : qint64(raw);
        *value = double(signedValue) / double(half);
    }
    return true;
}
struct PcmConversionStats { qint64 clippedSamples = 0; };
WaveAudioInfo devicePcmFormat(const WaveAudioInfo& input);
bool convertDevicePcm(const QByteArray& source, const WaveAudioInfo& format, QByteArray* output,
                      PcmConversionStats* stats, QString* error, const std::atomic_bool* cancelled = nullptr);
QString pcmConversionWarning(const WaveAudioInfo& format, const PcmConversionStats& stats);
bool validateWaveSamples(const QString& path, const WaveAudioInfo& format, const std::atomic_bool& cancelled, QString* error);
} // 命名空间 sceneforge::media
