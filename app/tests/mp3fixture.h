#pragma once
#include <QByteArray>
#include <QFile>

// 原创 MPEG-1 Layer III 静音帧：128 kbit/s、44.1 kHz、双声道、不填充。
// 零旁信息表示无频谱数据，其余为辅助填充；不依赖第三方录音或编码器。
inline bool writeSilentMp3(const QString& path)
{
    QByteArray frame(417, '\0'); frame.replace(0, 4, QByteArray::fromHex("fffb9000"));
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly)) return false;
    for (int i = 0; i < 40; ++i) if (file.write(frame) != frame.size()) return false;
    return true;
}
