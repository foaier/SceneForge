#include "../src/media/pcmsignalanalysis.h"
#include "highresolutionwavefixture.h"
#include <QCoreApplication>
#include <QTemporaryDir>
#include <bit>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>

namespace {
void require(bool ok, const QString& message)
{
    if (!ok) throw std::runtime_error(message.toStdString());
}
QByteArray tone(int rate, int frequency, int frames, int channels = 1, double amplitude = .1,
    double tailAmplitude = .1)
{
    QByteArray pcm(frames * channels * 4, '\0');
    for (int i = 0; i < frames; ++i) {
        const auto value = float((i < rate ? amplitude : tailAmplitude)
            * std::sin(2.0 * std::numbers::pi * frequency * i / rate));
        for (int channel = 0; channel < channels; ++channel)
            qToLittleEndian(std::bit_cast<quint32>(value), pcm.data() + (i * channels + channel) * 4);
    }
    return pcm;
}
QVariantMap measure(const QString& path, const QByteArray& pcm, int rate, int channels = 1,
    qint64 start = 0, qint64 end = -1)
{
    require(writeWaveFixture(path, highResolutionWave(pcm, 32, true, false, 0, channels, rate)), "write fixture");
    sceneforge::media::WaveAudioInfo format;
    QString error;
    require(sceneforge::media::probeWaveAudio(path, &format, &error), error);
    std::atomic_bool stop(false);
    const auto result = sceneforge::media::analyzePcmSignal(path, format, start,
        end < 0 ? format.frameCount : end, stop);
    require(result.success, result.error);
    return result.report;
}
void referenceValues(const QString& path)
{
    // Independent libebur128 reference, MLT source revision 11e84ec:
    // mono float32, 0.1-peak sine from t=0, four seconds, EBUR128_MODE_I.
    // Values were produced by ebur128_add_frames_float / ebur128_loudness_global,
    // not by SceneForge's filter or gating implementation.
    struct Reference { int rate, frequency; double lufs; };
    const Reference references[] = {
        {8000, 50, -27.421920300655}, {8000, 1000, -22.990711888827}, {8000, 3000, -19.471649847616},
        {16000, 50, -27.550726897430}, {16000, 1000, -22.963603348936}, {16000, 3000, -19.746094618211},
        {44100, 50, -27.633202297658}, {44100, 1000, -23.000846318539}, {44100, 3000, -19.888316853778},
        {48000, 50, -27.637025546511}, {48000, 1000, -23.003603643258}, {48000, 3000, -19.893606951013},
        {96000, 50, -27.658654950342}, {96000, 1000, -23.020906750170}, {96000, 3000, -19.921215058484}
    };
    double worst = 0;
    for (const auto& reference : references) {
        const auto report = measure(path, tone(reference.rate, reference.frequency, reference.rate * 4), reference.rate);
        const auto error = std::abs(report["integratedLufs"].toDouble() - reference.lufs);
        worst = std::max(worst, error);
        require(report["integratedLoudnessAvailable"].toBool() && error < .001,
            QString("Reference mismatch at %1 Hz / %2 Hz tone: measured %3, expected %4")
                .arg(reference.rate).arg(reference.frequency).arg(report["integratedLufs"].toDouble(), 0, 'f', 9)
                .arg(reference.lufs, 0, 'f', 9));
    }
    std::cout << "PASS 15 independent frequency/sample-rate references; worst LU error " << worst << '\n';
}
void windowsAndGates(const QString& path)
{
    for (const int rate : {8000, 8001, 11025, 22050, 44100, 48000, 96000}) {
        const int boundary = (rate * 4 + 9) / 10;
        const auto pcm = tone(rate, 1000, rate * 2);
        const auto shortClip = measure(path, pcm, rate, 1, 0, boundary - 1);
        require(!shortClip["integratedLoudnessAvailable"].toBool() && shortClip["integratedLufs"].isNull(),
            QString("Incomplete 400 ms window accepted at %1 Hz").arg(rate));
        const auto exact = measure(path, pcm, rate, 1, 0, boundary);
        require(exact["integratedLoudnessAvailable"].toBool() && exact["loudnessBlocks"].toInt() == 1,
            QString("First complete 400 ms window lost at %1 Hz").arg(rate));
        const auto full = measure(path, pcm, rate);
        require(full["loudnessBlocks"].toInt() == 17,
            QString("100 ms grid drift at %1 Hz: %2 windows").arg(rate).arg(full["loudnessBlocks"].toInt()));
        const auto offset = measure(path, pcm, rate, 1, 137, 137 + boundary);
        const auto sliced = measure(path, pcm.mid(137 * 4, boundary * 4), rate);
        require(offset["integratedLufs"] == sliced["integratedLufs"] && offset["loudnessBlocks"].toInt() == 1,
            "Selected source range did not reset the loudness time origin");
    }
    const auto belowGate = measure(path, tone(48000, 1000, 96000, 1, .00001, .00001), 48000);
    require(!belowGate["integratedLoudnessAvailable"].toBool() && belowGate["integratedLufs"].isNull(),
        "Sub -70 LUFS signal reported as integrated loudness");
    for (const auto tail : {.00001, .005}) {
        const auto report = measure(path, tone(48000, 1000, 192000, 1, .1, tail), 48000);
        const auto reference = tail == .00001 ? -23.709359115812 : -23.707442661052;
        require(report["integratedLoudnessAvailable"].toBool()
            && std::abs(report["integratedLufs"].toDouble() - reference) < .001,
            "Independent absolute/relative gating reference mismatch");
    }
    const auto mono = measure(path, tone(48000, 1000, 96000), 48000);
    const auto stereo = measure(path, tone(48000, 1000, 96000, 2), 48000, 2);
    require(std::abs(stereo["integratedLufs"].toDouble() - mono["integratedLufs"].toDouble() - 10 * std::log10(2)) < 1e-9,
        "Stereo energy was averaged instead of summed");
    std::cout << "PASS 400 ms edges, fractional 100 ms grid, selected ranges, both gates and stereo sum\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    QTemporaryDir root;
    try {
        require(root.isValid(), "temporary directory");
        windowsAndGates(root.filePath("signal.wav"));
        referenceValues(root.filePath("signal.wav"));
        return 0;
    } catch (const std::exception& error) { std::cerr << error.what() << '\n'; return 1; }
}
