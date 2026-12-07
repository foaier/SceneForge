#include "../../src/media/pcmmixer.h"
#include <QCoreApplication>
#include <chrono>
#include <thread>
#include <QtEndian>
#include <cmath>
#include <iostream>
#include <limits>
#include <stdexcept>

using namespace sceneforge::media;
namespace {
void require(bool value, const char* message) { if (!value) throw std::runtime_error(message); }
PcmMixInput constant(int rate, int channels, int bits, int milliseconds, double value)
{
    PcmMixInput input;
    auto& format = input.format;
    format.sampleRate = rate; format.channels = channels; format.bitsPerSample = bits;
    format.frameBytes = channels * bits / 8;
    format.frameCount = qint64(rate) * milliseconds / 1000;
    format.dataBytes = format.frameCount * format.frameBytes;
    input.pcm.resize(format.dataBytes);
    for (qint64 i = 0; i < format.frameCount * channels; ++i) {
        if (bits == 8) input.pcm[i] = static_cast<char>(128 + std::llround(value * 128));
        else qToLittleEndian<qint16>(qint16(std::llround(value * 32768)), input.pcm.data() + i * 2);
    }
    return input;
}
int sample(const PcmMixResult& result, int milliseconds, int channel = 0)
{ return qFromLittleEndian<qint16>(result.pcm.constData() + qint64(milliseconds) * 48 * 4 + channel * 2); }
void verifyFormatsAndPlacement()
{
    std::atomic_bool cancelled(false);
    for (const int rate : {8000, 16000, 44100, 48000, 96000})
        for (const int channels : {1, 2}) for (const int bits : {8, 16}) {
            auto input = constant(rate, channels, bits, 100, 0.25); input.startMilliseconds = 50;
            const auto original = input.pcm;
            auto output = mixPcmPreview({input}, cancelled);
            require(output.success && output.format.frameCount == 7200 && output.format.sampleRate == 48000, "Resampling length failed");
            require(sample(output, 20) == 0 && sample(output, 70) == 8192 && sample(output, 70, 1) == 8192, "Placement/channel mapping failed");
            require(input.pcm == original && output.clippedSampleCount == 0 && !output.silentOutput, "Source changed or false peak/silence");
        }
    auto stereo = constant(48000, 2, 16, 20, 0.25);
    for (qint64 i = 0; i < stereo.format.frameCount; ++i) qToLittleEndian<qint16>(-8192, stereo.pcm.data() + i * 4 + 2);
    const auto output = mixPcmPreview({stereo}, cancelled);
    require(output.success && sample(output, 10) == 8192 && sample(output, 10, 1) == -8192, "Stereo polarity lost");
    auto sine = constant(8000, 1, 16, 100, 0);
    for (qint64 i = 0; i < sine.format.frameCount; ++i)
        qToLittleEndian<qint16>(qint16(std::lround(8192 * std::sin(2 * 3.14159265358979323846 * 1000 * i / 8000))), sine.pcm.data() + i * 2);
    const auto interpolated = mixPcmPreview({sine}, cancelled);
    require(interpolated.success, "Band-limited interpolation failed");
    for (int frame = 960; frame < 3840; ++frame) {
        const auto expected = std::lround(8192 * std::sin(2 * 3.14159265358979323846 * 1000 * frame / 48000));
        require(std::abs(qFromLittleEndian<qint16>(interpolated.pcm.constData() + frame * 4) - expected) <= 1, "Nonconstant waveform/phase failed");
    }
}
void verifyMixAndDucking()
{
    std::atomic_bool cancelled(false);
    auto music = constant(48000, 2, 16, 300, 0.25); music.duckForDialogue = true;
    auto voice = constant(16000, 1, 16, 100, 0.25); voice.startMilliseconds = 100; voice.dialogue = true;
    auto output = mixPcmPreview({music, voice}, cancelled, 0.25, 20);
    require(output.success && sample(output, 50) == 8192 && sample(output, 150) == 10240 && sample(output, 250) == 8192, "Dialogue ducking failed");
    require(sample(output, 90) < 8192 && sample(output, 90) > 2048 && output.overlapFrameCount == 4800, "Duck ramp/overlap incorrect");
    voice.muted = true;
    output = mixPcmPreview({music, voice}, cancelled);
    require(sample(output, 150) == 8192 && output.overlapFrameCount == 0, "Muted voice still ducks music");
    music.gain = 2; music.duckForDialogue = false;
    output = mixPcmPreview({music}, cancelled);
    require(sample(output, 50) == 16384 && std::abs(output.rmsAfterClamp - 0.5) < 1e-9, "Gain/RMS incorrect");
    auto loud = constant(48000, 1, 16, 100, 0.75);
    output = mixPcmPreview({loud, loud}, cancelled);
    require(output.peakBeforeClamp == 1.5 && output.clippedSampleCount == 9600 && sample(output, 50) == 32767, "Clipping not detected/saturated");
    auto negative = constant(48000, 1, 16, 100, -0.75);
    output = mixPcmPreview({negative, negative}, cancelled);
    require(output.clippedSampleCount == 9600 && sample(output, 50) == -32768, "Negative saturation wrapped");
    loud.muted = true;
    output = mixPcmPreview({loud}, cancelled);
    require(output.silentOutput && output.rmsAfterClamp == 0 && output.peakBeforeClamp == 0, "Muted output is not silent");
}
void verifyLimitsAndCancellation()
{
    std::atomic_bool cancelled(false);
    auto input = constant(16000, 1, 16, 100, 0);
    require(!mixPcmPreview({}, cancelled).success, "Empty input accepted");
    auto bad = input; bad.pcm.append('x'); require(!mixPcmPreview({bad}, cancelled).success, "Misaligned PCM accepted");
    bad = input; bad.gain = std::numeric_limits<double>::quiet_NaN(); require(!mixPcmPreview({bad}, cancelled).success, "NaN gain accepted");
    bad = input; bad.startMilliseconds = 86400000; require(!mixPcmPreview({bad}, cancelled).success, "Unbounded output accepted");
    require(!mixPcmPreview({input}, cancelled, -0.1).success, "Invalid duck gain accepted");
    cancelled.store(true);
    auto output = mixPcmPreview({input}, cancelled);
    require(!output.success && output.cancelled && output.pcm.isEmpty(), "Cancelled mix exposed partial PCM");
    // 在足够长的实际运算期间取消，确认中间混音缓冲不会被当成完整输出。
    cancelled.store(false);
    QList<PcmMixInput> longer;
    const auto minute = constant(8000, 1, 8, 60000, 0.1);
    for (int i = 0; i < 64; ++i) longer.append(minute);
    std::atomic_bool started(false);
    std::jthread worker([&] { started.store(true); output = mixPcmPreview(longer, cancelled); });
    while (!started.load()) std::this_thread::yield();
    std::this_thread::sleep_for(std::chrono::milliseconds(15));
    cancelled.store(true); worker.join();
    require(!output.success && output.cancelled && output.pcm.isEmpty(), "In-flight cancellation exposed partial output");
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try {
        verifyFormatsAndPlacement(); verifyMixAndDucking(); verifyLimitsAndCancellation();
        std::cout << "PASS PCM conversion/placement, channel isolation, gain/mute/ducking ramps, overlap, clipping/RMS/silence, limits/cancellation; no device playback performed.\n";
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
