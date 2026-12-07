#pragma once
#include <QByteArray>
#include <QDataStream>
#include <QFile>

// 生成真实的 16 kHz 单声道 16 位静音 WAV，设备测试不会发出测试噪声。
inline bool writeSilentWave(const QString& path, int milliseconds = 800)
{
    QByteArray bytes;
    QDataStream stream(&bytes, QIODevice::WriteOnly);
    stream.setByteOrder(QDataStream::LittleEndian);
    const quint32 dataSize = quint32(milliseconds) * 32;
    stream.writeRawData("RIFF", 4); stream << quint32(36 + dataSize);
    stream.writeRawData("WAVEfmt ", 8); stream << quint32(16) << quint16(1) << quint16(1);
    stream << quint32(16000) << quint32(32000) << quint16(2) << quint16(16);
    stream.writeRawData("data", 4); stream << dataSize;
    bytes.append(QByteArray(dataSize, '\0'));
    QFile file(path);
    return file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size();
}
