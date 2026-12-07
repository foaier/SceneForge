#pragma once
#include <QByteArray>
#include <QFile>
#include <QtEndian>

// 小端 RIFF 样例支持标准/扩展 PCM；设备用例只写零采样，数值测试不播放。
inline QByteArray highResolutionWave(const QByteArray& pcm, int bits, bool floating = false,
                                    bool extended = false, int validBits = 0, int channels = 1, int rate = 48000)
{
    QByteArray format(extended ? 40 : 16, '\0');
    qToLittleEndian<quint16>(extended ? 0xfffe : floating ? 3 : 1, format.data());
    qToLittleEndian<quint16>(channels, format.data() + 2);
    qToLittleEndian<quint32>(rate, format.data() + 4);
    qToLittleEndian<quint32>(rate * channels * bits / 8, format.data() + 8);
    qToLittleEndian<quint16>(channels * bits / 8, format.data() + 12);
    qToLittleEndian<quint16>(bits, format.data() + 14);
    if (extended) {
        qToLittleEndian<quint16>(22, format.data() + 16);
        qToLittleEndian<quint16>(validBits ? validBits : bits, format.data() + 18);
        qToLittleEndian<quint32>(channels == 1 ? 4 : 3, format.data() + 20);
        const auto guid = QByteArray::fromHex(floating ? "0300000000001000800000aa00389b71" : "0100000000001000800000aa00389b71");
        format.replace(24, 16, guid);
    }
    QByteArray result("RIFF\0\0\0\0WAVE", 12);
    const auto append = [&](const char* name, const QByteArray& data) {
        result.append(name, 4); char count[4]; qToLittleEndian<quint32>(data.size(), count); result.append(count, 4);
        result += data; if (data.size() % 2) result += char{};
    };
    append("fmt ", format);
    if (floating) { QByteArray fact(4, '\0'); qToLittleEndian<quint32>(pcm.size() / (channels * bits / 8), fact.data()); append("fact", fact); }
    append("data", pcm);
    qToLittleEndian<quint32>(result.size() - 8, result.data() + 4);
    return result;
}
inline bool writeWaveFixture(const QString& path, const QByteArray& bytes)
{ QFile file(path); return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size(); }
