#include "waveaudio.h"
#include "pcmsample.h"

#include <QFile>
#include <QFileInfo>
#include <QtEndian>

namespace sceneforge::media {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
quint16 u16(const QByteArray& data, int offset) { return qFromLittleEndian<quint16>(data.constData() + offset); }
quint32 u32(const QByteArray& data, int offset) { return qFromLittleEndian<quint32>(data.constData() + offset); }
bool probe(QFile& file, WaveAudioInfo* result, QString* error, qint64 maximumFileBytes)
{
    if (maximumFileBytes < 12 || maximumFileBytes > maximumWaveFileLimit
        || file.size() < 12 || file.size() > maximumFileBytes)
        return fail(error, QStringLiteral("WAV 文件为空、过短或超过本次允许的文件大小。"));
    const auto header = file.read(12);
    if (header.size() != 12 || header.first(4) != "RIFF" || header.mid(8, 4) != "WAVE"
        || qint64(u32(header, 4)) + 8 != file.size())
        return fail(error, QStringLiteral("不是完整的 RIFF/WAVE 文件，或文件长度与声明不一致。"));
    WaveAudioInfo info;
    bool hasFormat = false, hasData = false;
    bool hasFact = false;
    quint32 declaredFrames = 0;
    qint64 offset = 12;
    int chunks = 0;
    while (offset < file.size()) {
        if (++chunks > 4096 || file.size() - offset < 8 || !file.seek(offset))
            return fail(error, QStringLiteral("WAV 数据块过多或数据块头不完整。"));
        const auto chunk = file.read(8);
        if (chunk.size() != 8) return fail(error, QStringLiteral("WAV 数据块无法完整读取。"));
        const qint64 length = u32(chunk, 4);
        const qint64 begin = offset + 8;
        const qint64 paddedLength = length + (length & 1);
        if (paddedLength > file.size() - begin)
            return fail(error, QStringLiteral("WAV 数据块超出文件范围。"));
        const auto name = chunk.first(4);
        if (name == "fmt ") {
            if (hasFormat || length < 16 || length > 40)
                return fail(error, QStringLiteral("WAV 格式块重复、过短或不在当前支持范围。"));
            const auto format = file.read(length);
            if (format.size() != length) return fail(error, QStringLiteral("WAV 格式块读取不完整。"));
            const auto tag = u16(format, 0);
            info.channels = u16(format, 2);
            info.sampleRate = static_cast<int>(u32(format, 4));
            info.frameBytes = u16(format, 12);
            info.bitsPerSample = u16(format, 14);
            if (tag == 1 || tag == 3) {
                if (length != 16 && (length != 18 || u16(format, 16) != 0))
                    return fail(error, QStringLiteral("WAV 格式扩展不受支持。"));
                info.floatingPoint = tag == 3;
            } else if (tag == 0xfffe) {
                if (length != 40 || u16(format, 16) != 22)
                    return fail(error, QStringLiteral("WAV 扩展格式头不完整。"));
                const auto subtype = format.mid(24, 16);
                const auto integerId = QByteArray::fromHex("0100000000001000800000aa00389b71");
                const auto floatId = QByteArray::fromHex("0300000000001000800000aa00389b71");
                if (subtype != integerId && subtype != floatId)
                    return fail(error, QStringLiteral("WAV 扩展格式不是受支持的整数或浮点 PCM。"));
                info.floatingPoint = subtype == floatId;
                info.validBitsPerSample = u16(format, 18);
                if (info.validBitsPerSample <= 0 || info.validBitsPerSample > info.bitsPerSample)
                    return fail(error, QStringLiteral("WAV 扩展格式的有效位深无效。"));
                if (info.validBitsPerSample == info.bitsPerSample) info.validBitsPerSample = 0;
                const auto mask = u32(format, 20);
                if (mask && !((info.channels == 1 && mask == 4) || (info.channels == 2 && mask == 3)))
                    return fail(error, QStringLiteral("当前 WAV 入口只支持单声道中央或双声道左右布局，不能猜测其他扬声器映射。"));
            } else return fail(error, QStringLiteral("当前 WAV 入口仅支持未压缩整数 PCM 和 32 位浮点采样。"));
            if (!supportedPcmFormat(info) || u32(format, 8) != quint32(info.sampleRate * info.frameBytes))
                return fail(error, QStringLiteral("WAV 参数无效；支持单/双声道、8–96 kHz、8/16/24/32 位整数和 32 位浮点。"));
            hasFormat = true;
        } else if (name == "fact") {
            if (hasFact || length < 4) return fail(error, QStringLiteral("WAV 采样计数块重复或不完整。"));
            const auto fact = file.read(4);
            if (fact.size() != 4) return fail(error, QStringLiteral("无法读取 WAV 采样计数。"));
            declaredFrames = u32(fact, 0); hasFact = true;
        } else if (name == "data") {
            if (hasData || length == 0) return fail(error, QStringLiteral("WAV 音频数据为空或含多个数据块。"));
            info.dataOffset = begin;
            info.dataBytes = length;
            hasData = true;
        }
        offset = begin + paddedLength;
    }
    if (!hasFormat || !hasData || info.dataBytes % info.frameBytes != 0)
        return fail(error, QStringLiteral("WAV 缺少格式/音频数据，或末尾采样帧不完整。"));
    info.frameCount = info.dataBytes / info.frameBytes;
    if (hasFact && declaredFrames != info.frameCount) return fail(error, QStringLiteral("WAV 声明的采样数与实际数据不一致。"));
    *result = info;
    if (error) error->clear();
    return true;
}
bool open(const QString& path, QFile* file, QString* error)
{
    const QFileInfo info(path);
    if (!info.isFile() || info.isSymLink()) return fail(error, QStringLiteral("请选择存在的本机音频原件，不能使用文件链接。"));
    file->setFileName(path);
    if (!file->open(QIODevice::ReadOnly)) return fail(error, QStringLiteral("无法读取音频文件。"));
    return true;
}
} // 匿名命名空间

qint64 WaveAudioInfo::durationMilliseconds() const
{
    return sampleRate > 0 ? frameCount * 1000 / sampleRate : 0;
}
bool probeWaveAudio(const QString& path, WaveAudioInfo* result, QString* error, qint64 maximumFileBytes)
{
    if (!result) return fail(error, QStringLiteral("缺少音频探测结果接收对象。"));
    QFile file;
    return open(path, &file, error) && probe(file, result, error, maximumFileBytes);
}
bool readWaveAudioFrames(const QString& path, const WaveAudioInfo& expected,
    qint64 firstFrame, qint64 endFrame, QByteArray* pcm, QString* error, qint64 maximumFileBytes)
{
    if (!pcm) return fail(error, QStringLiteral("缺少音频片段接收对象。"));
    QFile file;
    WaveAudioInfo actual;
    if (!open(path, &file, error) || !probe(file, &actual, error, maximumFileBytes)) return false;
    if (actual != expected) return fail(error, QStringLiteral("音频文件结构已变化，请重新探测后试听。"));
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > actual.frameCount)
        return fail(error, QStringLiteral("试听范围必须位于音频内，且结束时间晚于开始时间。"));
    const qint64 size = (endFrame - firstFrame) * actual.frameBytes;
    if (size > 32LL * 1024 * 1024) return fail(error, QStringLiteral("当前单次 PCM 试听片段不能超过 32 MiB，请缩小试听范围。"));
    if (!file.seek(actual.dataOffset + firstFrame * actual.frameBytes)) return fail(error, QStringLiteral("无法定位音频片段。"));
    const auto data = file.read(size);
    if (data.size() != size) return fail(error, QStringLiteral("音频片段读取不完整，原件未改动。"));
    *pcm = data;
    if (error) error->clear();
    return true;
}
} // 命名空间 sceneforge::media
