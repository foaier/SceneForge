#include "../../src/media/waveaudio.h"
#include "../../src/platform/pcmaudiooutput.h"

#include <QCoreApplication>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QTemporaryDir>
#include <QTimer>
#include <QtEndian>
#include <iostream>
#include <stdexcept>

using namespace sceneforge;
namespace {
void require(bool value, const QString& message) { if (!value) throw std::runtime_error(message.toStdString()); }
void u16(QByteArray& data, quint16 value) { char bytes[2]; qToLittleEndian(value, bytes); data.append(bytes, 2); }
void u32(QByteArray& data, quint32 value) { char bytes[4]; qToLittleEndian(value, bytes); data.append(bytes, 4); }
QByteArray chunk(const QByteArray& name, const QByteArray& data)
{
    QByteArray result = name; u32(result, quint32(data.size())); result += data;
    if (data.size() % 2) result.append('\0');
    return result;
}
QByteArray wave(int rate, int channels, int bits, const QByteArray& pcm, bool extra = false)
{
    QByteArray format;
    u16(format, 1); u16(format, quint16(channels)); u32(format, quint32(rate));
    u32(format, quint32(rate * channels * bits / 8)); u16(format, quint16(channels * bits / 8)); u16(format, quint16(bits));
    QByteArray body("WAVE");
    if (extra) body += chunk("JUNK", "odd");
    body += chunk("fmt ", format); body += chunk("data", pcm);
    QByteArray result("RIFF"); u32(result, quint32(body.size())); return result + body;
}
void write(const QString& path, const QByteArray& data)
{
    QFile file(path); require(file.open(QIODevice::WriteOnly) && file.write(data) == data.size(), "Fixture write failed");
}
void verifyWaveParsing()
{
    QTemporaryDir root;
    const auto path = root.filePath(QStringLiteral("中文 空格 #&() 录音.wav"));
    QString error;
    for (int rate : {8000, 16000, 44100, 48000, 96000})
        for (int channels : {1, 2}) for (int bits : {8, 16}) {
            const int frameBytes = channels * bits / 8;
            QByteArray samples(rate * frameBytes, '\0');
            for (qsizetype i = 0; i < samples.size(); ++i) samples[i] = char(i % 251);
            const auto data = wave(rate, channels, bits, samples, true);
            write(path, data);
            media::WaveAudioInfo info;
            require(media::probeWaveAudio(path, &info, &error), error);
            require(info.sampleRate == rate && info.channels == channels && info.bitsPerSample == bits
                && info.frameCount == rate && info.durationMilliseconds() == 1000, "WAV metadata mismatch");
            QByteArray clip;
            require(media::readWaveAudioFrames(path, info, 10, 20, &clip, &error), error);
            require(clip == samples.mid(10 * frameBytes, 10 * frameBytes), "Slice not sample aligned");
            require(!media::readWaveAudioFrames(path, info, -1, 20, &clip, &error)
                && !media::readWaveAudioFrames(path, info, 0, rate + 1, &clip, &error)
                && !media::readWaveAudioFrames(path, info, 2, 2, &clip, &error), "Invalid range accepted");
            QFile check(path); require(check.open(QIODevice::ReadOnly) && check.readAll() == data, "Preview changed source");
        }
    const auto good = wave(16000, 1, 16, QByteArray(3200, '\0'));
    QList<QByteArray> invalid{QByteArray{}, "not audio", good.first(30), good + "trailing",
        wave(16000, 1, 24, QByteArray(3200, '\0')), wave(16000, 3, 16, QByteArray(3200, '\0')),
        wave(100, 1, 16, QByteArray(3200, '\0')), wave(16000, 1, 16, QByteArray{}),
        wave(16000, 1, 16, QByteArray(3, '\0'))};
    auto malformed = good;
    qToLittleEndian<quint32>(0xFFFFFFFFu, malformed.data() + 40); invalid.append(malformed);
    malformed = good; qToLittleEndian<quint16>(3, malformed.data() + 20); invalid.append(malformed);
    malformed = good; qToLittleEndian<quint32>(1, malformed.data() + 28); invalid.append(malformed);
    for (const auto& data : invalid) {
        write(path, data);
        media::WaveAudioInfo info;
        require(!media::probeWaveAudio(path, &info, &error) && !error.isEmpty(), "Malformed/unsupported WAV accepted");
    }
    write(path, good);
    media::WaveAudioInfo info;
    require(media::probeWaveAudio(path, &info, &error), error);
    write(path, wave(48000, 1, 16, QByteArray(3200, '\0')));
    QByteArray clip("unchanged");
    require(!media::readWaveAudioFrames(path, info, 0, 100, &clip, &error) && clip == "unchanged", "Changed source structure accepted");
    // 稀疏文件验证片段上限，避免为测试分配整个长录音。
    const qint64 bigSize = 34LL * 1024 * 1024;
    auto header = good.first(44);
    qToLittleEndian<quint32>(quint32(bigSize + 36), header.data() + 4);
    qToLittleEndian<quint32>(quint32(bigSize), header.data() + 40);
    write(path, header);
    { QFile large(path); require(large.open(QIODevice::ReadWrite) && large.resize(bigSize + 44), "Sparse fixture failed"); }
    require(media::probeWaveAudio(path, &info, &error)
        && !media::readWaveAudioFrames(path, info, 0, info.frameCount, &clip, &error), "Unbounded playback read accepted");
    std::cout << "PASS: PCM WAV metadata, sample slices, malformed inputs, source preservation and limits\n";
}
void verifyDevice()
{
    platform::PcmAudioOutput player;
    media::WaveAudioInfo info;
    info.channels = 1; info.sampleRate = 16000; info.bitsPerSample = 16; info.frameBytes = 2;
    QString error;
    require(!player.start(info, {}, &error), "Empty PCM accepted");
    // 全零 PCM 是静音，只验证设备状态与完成/停止语义，不把它当作人工听感验收。
    if (!player.start(info, QByteArray(16000, '\0'), &error)) {
        std::cout << "DEVICE_UNAVAILABLE: " << error.toStdString() << '\n';
        return;
    }
    bool finished = false;
    QEventLoop loop;
    QObject::connect(&player, &platform::PcmAudioOutput::finished, &loop, [&] { finished = true; loop.quit(); });
    QTimer::singleShot(5000, &loop, &QEventLoop::quit);
    loop.exec();
    require(finished && !player.playing(), "Device completion not reported");
    require(player.start(info, QByteArray(32000, '\0'), &error), error);
    require(player.stop(&error) && !player.playing(), error);
    require(player.start(info, QByteArray(1600, '\0'), &error) && player.stop(&error), error);
    std::cout << "PASS: Windows PCM device silent output, natural completion, cancellation and restart\n";
}
} // 匿名命名空间
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { verifyWaveParsing(); verifyDevice(); return 0; }
    catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
