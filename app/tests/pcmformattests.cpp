#include "../src/media/pcmsample.h"
#include "../src/media/pcmresampler.h"
#include "../src/media/pcmmixer.h"
#include "../src/media/dialogueaudiojob.h"
#include "../src/media/audiodecodesnapshot.h"
#include "highresolutionwavefixture.h"
#include <QCoreApplication>
#include <QDir>
#include <QTemporaryDir>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool ok, const QString& message) { if (!ok) throw std::runtime_error(message.toStdString()); }
WaveAudioInfo layout(int bits, bool floating = false, int valid = 0)
{ WaveAudioInfo f{1, 48000, bits, bits / 8, 1, 0, bits / 8}; f.floatingPoint = floating; f.validBitsPerSample = valid; return f; }
QByteArray floatBytes(std::initializer_list<float> samples)
{
    QByteArray result;
    for (float value : samples) { char bytes[4]; qToLittleEndian<quint32>(std::bit_cast<quint32>(value), bytes); result.append(bytes, 4); }
    return result;
}
void samplePrecision()
{
    for (int bits : {24, 32}) {
        const auto f = layout(bits);
        for (const auto raw : {quint32(0), quint32(1), quint32((quint64(1) << (bits - 1)) - 1),
                               quint32(quint64(1) << (bits - 1)), quint32((quint64(1) << bits) - 1)}) {
            char bytes[4]; qToLittleEndian<quint32>(raw, bytes); double actual = 0;
            const auto half = qint64(1) << (bits - 1);
            const double expected = double(raw >= half ? qint64(raw) - half * 2 : raw) / half;
            require(decodePcmSample(bytes, f, &actual) && actual == expected, "integer sign/low-bit precision");
            PcmResampler resampler(48000); std::vector<StereoSample> output; QString error; std::atomic_bool stop(false);
            require(resampler.render(f, 1, 0, 1, [&](qint64, qint64, QString*) { return QByteArray(bytes, bits / 8); }, stop, &output, &error)
                && output[0][0] == expected && output[0][1] == expected, "resampler quantized source: " + error);
        }
    }
    const auto f = layout(32, true); double value = 0;
    require(decodePcmSample(floatBytes({2.0f}).constData(), f, &value) && value == 2, "float headroom clipped at decode");
    for (float bad : {std::numeric_limits<float>::infinity(), -std::numeric_limits<float>::infinity(), std::numeric_limits<float>::quiet_NaN()})
        require(!decodePcmSample(floatBytes({bad}).constData(), f, &value), "nonfinite sample accepted");
    auto ext = layout(32, false, 24); char bytes[4]; qToLittleEndian<quint32>(0x7fffff00, bytes);
    require(decodePcmSample(bytes, ext, &value) && value == 8388607.0 / 8388608, "valid-bit normalization");
    bytes[0] = 1; require(!decodePcmSample(bytes, ext, &value), "dirty padding accepted");
    QString error; QByteArray converted; PcmConversionStats stats; std::atomic_bool stop(false);
    require(convertDevicePcm(floatBytes({2, -2, .5f, std::numeric_limits<float>::max()}), f, &converted, &stats, &error), error);
    require(stats.clippedSamples == 3 && qFromLittleEndian<qint16>(converted.data()) == 32767
        && qFromLittleEndian<qint16>(converted.data() + 2) == -32768 && qFromLittleEndian<qint16>(converted.data() + 4) == 16384
        && qFromLittleEndian<qint16>(converted.data() + 6) == 32767 && pcmConversionWarning(f, stats).contains("3"), "device conversion/clipping warning");
    stop.store(true); require(!convertDevicePcm(floatBytes({0}), f, &converted, &stats, &error, &stop) && converted.isEmpty(), "conversion cancellation");
    std::cout << "PASS integer low bits, signed endpoints, float headroom/nonfinite, padding and bounded conversion\n";
}
void mixing()
{
    std::atomic_bool stop(false);
    PcmMixInput source; source.format = layout(32, true); source.pcm = floatBytes({2, -2, .5f}); source.gain = .25;
    auto mixed = mixPcmPreview({source}, stop);
    require(mixed.success && mixed.clippedSampleCount == 0 && mixed.peakBeforeClamp == .5
        && qFromLittleEndian<qint16>(mixed.pcm.data()) == 16384 && qFromLittleEndian<qint16>(mixed.pcm.data() + 4) == -16384,
        "float headroom lost before mixing: " + mixed.error);
    source.gain = 1; source.pcm = floatBytes({std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()});
    mixed = mixPcmPreview({source}, stop);
    require(mixed.success && mixed.clippedSampleCount == 4 && std::isfinite(mixed.peakBeforeClamp)
        && qFromLittleEndian<qint16>(mixed.pcm.data()) == 32767 && qFromLittleEndian<qint16>(mixed.pcm.data() + 4) == -32768, "large float quantization overflow");
    source.pcm = floatBytes({std::numeric_limits<float>::quiet_NaN()}); require(!mixPcmPreview({source}, stop).success, "NaN mixed");
    // 多个低于 16 位量化单位的输入先叠加，输出可观察到；提前降为 16 位会得到零。
    source.format = layout(24); source.gain = 1; source.pcm = QByteArray::fromHex("400000");
    mixed = mixPcmPreview({source, source, source, source}, stop);
    require(mixed.success && qFromLittleEndian<qint16>(mixed.pcm.data()) == 1, "24-bit details discarded before summing");
    std::cout << "PASS high-resolution sum, headroom gain, final saturation and nonfinite rejection\n";
}
void files()
{
    QTemporaryDir root; const auto path = root.filePath("input.wav"); std::atomic_bool stop(false); QString error;
    for (const int bits : {24, 32}) for (bool extended : {false, true}) for (bool floating : {false, true}) {
        if (floating && bits != 32) continue;
        const auto pcm = floating ? floatBytes({0, 2, -.5f}) : QByteArray(bits / 8 * 3, '\0');
        const auto wav = highResolutionWave(pcm, bits, floating, extended);
        require(writeWaveFixture(path, wav), "fixture");
        auto imported = importDialogueRecording(root.path(), path, stop); require(imported.success, imported.error);
        require(imported.format.bitsPerSample == bits && imported.format.floatingPoint == floating, "format probe");
        QVariantMap asset{{"relativePath", imported.asset.relativePath}, {"sha256", imported.asset.sha256}, {"fileSize", imported.asset.fileSize}};
        AudioDecodeSnapshot decoded;
        require(decoded.prepare(root.path(), asset, stop, &error) && decoded.format() == imported.format, error);
        QByteArray raw; require(readWaveAudioFrames(decoded.pcmPath(), decoded.format(), 0, 3, &raw, &error) && raw == pcm, "snapshot quantized source");
        auto read = readRecordingFrames(root.path(), asset, imported.format, 1, 3, stop);
        require(read.success && read.format.bitsPerSample == 16 && read.pcm.size() == 4 && !read.warning.isEmpty(), read.error);
        if (floating) require(read.warning.contains("1 个样本") && qFromLittleEndian<qint16>(read.pcm.data()) == 32767, "clipping hidden from job");
        QFile stored(QDir(root.path()).filePath(imported.asset.relativePath));
        require(stored.open(QIODevice::ReadOnly) && stored.readAll() == wav, "original modified"); stored.close();
        require(removeUnregisteredRecording(root.path(), imported.asset), "cleanup");
    }
    const auto extended = highResolutionWave(QByteArray::fromHex("0001000000ffff7f"), 32, false, true, 24);
    require(writeWaveFixture(path, extended), "fixture"); auto imported = importSoundRecording(root.path(), path, stop);
    require(imported.success && imported.format.validBitsPerSample == 24 && removeUnregisteredRecording(root.path(), imported.asset), imported.error);
    QList<QByteArray> malformed;
    for (int offset : {36, 38, 40, 44}) { auto bad = extended; bad[offset] = char(0xff); malformed.append(bad); }
    auto bad = extended; bad[38] = 0; bad[39] = 0; malformed.append(bad);
    bad = extended; bad[4] = 0; malformed.append(bad);
    bad = extended; bad[68] = 1; malformed.append(bad); // 非零的低八位。
    bad = highResolutionWave(floatBytes({0}), 32, true); bad[44] = 2; malformed.append(bad); // fact 与 data 不符。
    malformed.append(highResolutionWave(floatBytes({std::numeric_limits<float>::quiet_NaN()}), 32, true));
    malformed.append(highResolutionWave(floatBytes({std::numeric_limits<float>::infinity()}), 32, true));
    for (const auto& bytes : malformed) {
        require(writeWaveFixture(path, bytes), "bad fixture");
        const auto rejected = importSoundRecording(root.path(), path, stop);
        require(!rejected.success && !rejected.error.isEmpty() && QDir(root.filePath("media/originals/sound-audio")).entryList(QDir::Files).isEmpty(), "malformed header/sample imported or leaked");
    }
    std::cout << "PASS standard/extensible PCM and float import, raw snapshots, exact audition range, fact/GUID/mask/padding corruption and cleanup\n";
}
void largeDerivedCache()
{
    QTemporaryDir root; const auto path = root.filePath("large-derived.wav");
    const qint64 dataBytes = defaultWaveFileLimit + 8;
    QByteArray header(44, '\0'); header.replace(0, 4, "RIFF");
    qToLittleEndian<quint32>(dataBytes + 36, header.data() + 4); header.replace(8, 8, "WAVEfmt ");
    qToLittleEndian<quint32>(16, header.data() + 16); qToLittleEndian<quint16>(3, header.data() + 20);
    qToLittleEndian<quint16>(2, header.data() + 22); qToLittleEndian<quint32>(48000, header.data() + 24);
    qToLittleEndian<quint32>(384000, header.data() + 28); qToLittleEndian<quint16>(8, header.data() + 32);
    qToLittleEndian<quint16>(32, header.data() + 34); header.replace(36, 4, "data");
    qToLittleEndian<quint32>(dataBytes, header.data() + 40);
    QFile file(path); const auto tail = floatBytes({.25f, -.5f, .75f, -.25f});
    require(file.open(QIODevice::WriteOnly) && file.write(header) == header.size() && file.resize(44 + dataBytes)
        && file.seek(44 + dataBytes - tail.size()) && file.write(tail) == tail.size(), "large derived fixture");
    file.close();
    QString error; WaveAudioInfo format;
    require(!probeWaveAudio(path, &format, &error) && format.frameCount == 0, "ordinary import budget unexpectedly expanded");
    require(!probeWaveAudio(path, &format, &error, maximumWaveFileLimit + 1), "unbounded wave budget accepted");
    require(probeWaveAudio(path, &format, &error, 44 + dataBytes) && format.frameCount == dataBytes / 8, error);
    QByteArray bytes("previous");
    require(!readWaveAudioFrames(path, format, format.frameCount - 2, format.frameCount, &bytes, &error)
        && bytes == "previous", "ordinary frame reader accepted oversized cache");
    PcmResampler reader(48000); std::atomic_bool cancelled(false); std::vector<StereoSample> output;
    qint64 readCount = 0;
    const auto read = [&](qint64 first, qint64 end, QString* failure) {
        readCount += end - first; QByteArray block;
        if (!readWaveAudioFrames(path, format, first, end, &block, failure, maximumWaveFileLimit)) return QByteArray{};
        return block;
    };
    require(reader.render(format, format.frameCount, format.frameCount - 2, 2, read, cancelled, &output, &error)
        && output == std::vector<StereoSample>{{.25, -.5}, {.75, -.25}} && readCount == 2, "large cache tail lost or read unbounded: " + error);
    require(!reader.render(format, maximumWaveFileLimit / format.frameBytes + 1, 0, 2, read, cancelled, &output, &error),
        "source span exceeded resampling resource budget");
    std::cout << "PASS >512 MiB derived float cache tail read/resampling with explicit 1 GiB budget; ordinary import limit preserved\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { samplePrecision(); mixing(); files(); largeDerivedCache(); return 0; }
    catch (const std::exception& e) { std::cerr << e.what() << '\n'; return 1; }
}
