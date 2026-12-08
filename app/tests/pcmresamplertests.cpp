#include "../src/media/pcmresampler.h"
#include "../src/media/pcmmixrenderer.h"
#include <QCoreApplication>
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <iostream>
#include <numbers>
#include <stdexcept>
#include <thread>

using namespace sceneforge::media;
namespace {
constexpr double pi = std::numbers::pi_v<double>;
void require(bool ok, const char* message) { if (!ok) throw std::runtime_error(message); }
struct Signal {
    WaveAudioInfo format;
    QByteArray bytes;
    explicit Signal(int rate, int channels = 2, int bits = 16, int milliseconds = 200)
        : format{channels, rate, bits, channels * bits / 8, qint64(rate) * milliseconds / 1000, 0,
                 qint64(rate) * milliseconds / 1000 * channels * bits / 8}, bytes(format.dataBytes, bits == 8 ? char(128) : char(0)) {}
    void set(qint64 frame, double left, double right) {
        for (int channel = 0; channel < format.channels; ++channel) {
            const double value = channel == 0 ? left : right;
            auto* target = bytes.data() + frame * format.frameBytes + channel * format.bitsPerSample / 8;
            if (format.bitsPerSample == 8) *target = char(128 + std::lround(value * 128));
            else qToLittleEndian<qint16>(qint16(std::lround(value * 32768)), target);
        }
    }
    void sine(double frequency, double rightFrequency = 0) {
        for (qint64 frame = 0; frame < format.frameCount; ++frame)
            set(frame, .25 * std::sin(2 * pi * frequency * frame / format.sampleRate),
                rightFrequency ? .125 * std::sin(2 * pi * rightFrequency * frame / format.sampleRate) : 0);
    }
    PcmFrameReader reader(qint64* largest = nullptr) const {
        return [this, largest](qint64 first, qint64 end, QString*) {
            require(first >= 0 && end > first && end <= format.frameCount, "reader escaped selected clip");
            if (largest) *largest = std::max(*largest, end - first);
            return bytes.mid(first * format.frameBytes, (end - first) * format.frameBytes);
        };
    }
};
std::vector<StereoSample> render(const Signal& signal, int blockFrames = 4800)
{
    PcmResampler resampler(signal.format.sampleRate); std::atomic_bool cancelled{false}; QString error;
    const auto frames = (signal.format.frameCount * 48000 + signal.format.sampleRate - 1) / signal.format.sampleRate;
    std::vector<StereoSample> result;
    for (qint64 first = 0; first < frames; first += blockFrames) {
        std::vector<StereoSample> block;
        require(resampler.render(signal.format, signal.format.frameCount, first, std::min(qint64(blockFrames), frames - first),
            signal.reader(), cancelled, &block, &error), error.toUtf8().constData());
        result.insert(result.end(), block.begin(), block.end());
    }
    return result;
}
double rms(const std::vector<StereoSample>& values, int channel)
{
    double energy = 0;
    for (size_t i = 960; i < values.size() - 960; ++i) energy += values[i][size_t(channel)] * values[i][size_t(channel)];
    return std::sqrt(energy / (values.size() - 1920));
}
double amplitude(const std::vector<StereoSample>& values, double frequency, int channel = 0)
{
    double real = 0, imaginary = 0;
    for (size_t i = 960; i < values.size() - 960; ++i) {
        real += values[i][size_t(channel)] * std::cos(2 * pi * frequency * i / 48000);
        imaginary += values[i][size_t(channel)] * std::sin(2 * pi * frequency * i / 48000);
    }
    return 2 * std::hypot(real, imaginary) / (values.size() - 1920);
}
void spectralQuality()
{
    double worstPassDb = 0, leastStopDb = 200, worstError = 0;
    for (int rate : {8000, 16000, 32000, 44100, 44117, 48000, 88200, 96000}) {
        for (double frequency : {1000.0, .4 * std::min(rate, 48000)}) {
            Signal signal(rate); signal.sine(frequency); const auto output = render(signal);
            const auto db = 20 * std::log10(rms(output, 0) / (.25 / std::sqrt(2.0)));
            require(std::abs(db) < .1, "passband deviated more than 0.1 dB");
            require(rms(output, 1) == 0, "resampling leaked into silent stereo channel");
            worstPassDb = std::max(worstPassDb, std::abs(db));
            if (frequency == 1000) {
                double energy = 0;
                for (size_t i = 960; i < output.size() - 960; ++i) {
                    const double error = output[i][0] - .25 * std::sin(2 * pi * 1000 * i / 48000);
                    energy += error * error;
                }
                const auto error = std::sqrt(energy / (output.size() - 1920));
                worstError = std::max(worstError, error); require(error < 0.000025, "fractional-phase waveform error or delay");
            }
        }
    }
    // 44.1 kHz 音乐的高频通带另测至 20 kHz，不只以语音带宽证明品质。
    Signal music(44100); music.sine(20000); const auto top = render(music);
    require(std::abs(20 * std::log10(rms(top, 0) / (.25 / std::sqrt(2.0)))) < .1, "20 kHz music passband loss");
    for (int rate : {88200, 96000}) for (double frequency : {24010.0, 24100.0, 25000.0, 26000.0, 30000.0, 40000.0}) {
        Signal signal(rate); signal.sine(frequency); const auto output = render(signal);
        const double attenuation = -20 * std::log10(std::max(rms(output, 0), 1e-20) / (.25 / std::sqrt(2.0)));
        require(attenuation >= 70, "out-of-band input folded into audible output"); leastStopDb = std::min(leastStopDb, attenuation);
    }
    for (const auto rates : {std::array<int, 3>{8000, 1000, 7000}, {16000, 3000, 13000}, {32000, 10000, 22000}}) {
        Signal signal(rates[0]); signal.sine(rates[1]); const auto output = render(signal);
        const double attenuation = -20 * std::log10(std::max(amplitude(output, rates[2]), 1e-20) / .25);
        require(attenuation >= 70, "upsampling image not suppressed"); leastStopDb = std::min(leastStopDb, attenuation);
    }
    std::cout << "PASS passband <=0.1 dB (measured " << worstPassDb << "), stopband/images >=70 dB (measured "
              << leastStopDb << "), 1 kHz waveform RMS error " << worstError << "; stereo silent channel unchanged\n";
}
void coordinatesAndBounds()
{
    std::atomic_bool cancelled{false}; QString error; qint64 largest = 0;
    for (int rate : {8000, 44100, 44117, 48000, 96000}) {
        Signal signal(rate); signal.sine(1000, 3000);
        const auto full = render(signal), blocks = render(signal, 137);
        require(full == blocks, "block boundaries changed resampling phase or halo");
        PcmResampler sampler(rate); std::vector<StereoSample> window;
        require(sampler.render(signal.format, signal.format.frameCount, 1901, 991, signal.reader(&largest), cancelled, &window, &error), "selected range failed");
        require(std::equal(window.begin(), window.end(), full.begin() + 1901), "selected range read as new clip");
        require(largest <= 2 * 991 + 2 * PcmResampler::radius + 2, "input read unbounded");
        for (int bits : {8, 16}) for (int channels : {1, 2}) {
            Signal constant(rate, channels, bits, 2);
            for (qint64 frame = 0; frame < constant.format.frameCount; ++frame) constant.set(frame, .25, -.125);
            const auto values = render(constant, 7);
            for (const auto& value : values)
                require(std::abs(value[0] - .25) < 1e-12 && std::abs(value[1] - (channels == 1 ? .25 : -.125)) < 1e-12,
                    "DC gain, edge extension or channel mapping changed");
        }
        Signal impulse(rate); impulse.set(rate / 10, .5, 0); const auto values = render(impulse, 997);
        require(values == render(impulse, 137), "silence shortcut changed impulse boundary results");
        const auto peak = std::max_element(values.begin(), values.end(), [](const auto& a, const auto& b) { return a[0] < b[0]; });
        require(std::abs(std::distance(values.begin(), peak) - 4800) <= 1, "filter shifted clip position");
    }
    Signal identity(48000); identity.sine(17000, 11000); const auto same = render(identity, 73);
    for (size_t i = 0; i < same.size(); ++i) for (int channel = 0; channel < 2; ++channel)
        require(std::lround(same[i][size_t(channel)] * 32768) == qFromLittleEndian<qint16>(identity.bytes.constData() + i * 4 + channel * 2),
            "48 kHz source changed unnecessarily");
    Signal single(8000); single.format.frameCount = 1; single.bytes.resize(4); single.set(0, .25, -.125);
    const auto edge = render(single, 1); require(edge.size() == 6 && std::abs(edge.back()[0] - .25) < 1e-12, "one-sample clip changed duration or overread");
    std::cout << "PASS exact block/window equivalence, bounded halo, 20 format/DC combinations, same-rate identity, one-sample edges and compensated impulse timing\n";
}
void sourceHandleCoordinates()
{
    Signal signal(44100); signal.sine(1000, 700); PcmResampler sampler(44100);
    std::atomic_bool cancelled{false}; QString error; std::vector<StereoSample> full, selected, block;
    require(sampler.render(signal.format, signal.format.frameCount, 0, 9600, signal.reader(), cancelled, &full, &error), "full source reference");
    // 147 个原生采样恰好对应 160 个输出采样，前后余量必须等于原件相同位置的实际结果。
    require(sampler.renderFromSource(signal.format, signal.format.frameCount, 147, -100, 1000, signal.reader(), cancelled, &selected, &error)
        && std::equal(selected.begin(), selected.end(), full.begin() + 60), "signed handle phase differs from whole source");
    require(sampler.renderFromSource(signal.format, signal.format.frameCount, 147, 8977, 463, signal.reader(), cancelled, &selected, &error)
        && std::equal(selected.begin(), selected.end(), full.begin() + 9137), "tail handle or original edge changed");
    // 非整输出采样的原生锚点，依据已知双声道正弦的实际时间检查相位，不能四舍五入锚点。
    require(sampler.renderFromSource(signal.format, signal.format.frameCount, 137, 1000, 2000, signal.reader(), cancelled, &selected, &error), "fractional source anchor");
    double maximum = 0;
    for (int i = 0; i < 2000; ++i) {
        const double time = 137.0 / 44100 + (1000 + i) / 48000.0;
        maximum = std::max(maximum, std::abs(selected[size_t(i)][0] - .25 * std::sin(2 * pi * 1000 * time)));
        maximum = std::max(maximum, std::abs(selected[size_t(i)][1] - .125 * std::sin(2 * pi * 700 * time)));
    }
    require(maximum < .00006, "fractional handle phase rounded away");
    require(sampler.renderFromSource(signal.format, signal.format.frameCount, 137, 2003, 997, signal.reader(), cancelled, &block, &error)
        && std::equal(block.begin(), block.end(), selected.begin() + 1003), "random handle read differs");
    require(!sampler.renderFromSource(signal.format, signal.format.frameCount, 137, -150, 100, signal.reader(), cancelled, &block, &error)
        && block.empty(), "read before original source accepted");
    require(!sampler.renderFromSource(signal.format, signal.format.frameCount, 147, 9440, 1, signal.reader(), cancelled, &block, &error)
        && block.empty(), "read after original source accepted");
    std::cout << "PASS signed source handles, full-source identity, fractional native anchor, random windows and raw source bounds; max_error=" << maximum << '\n';
}
void productPathAndFailures()
{
    Signal signal(96000); signal.sine(30000); std::atomic_bool cancelled{false}; QString error;
    PcmMixSource source{signal.format, signal.format.frameCount, 17, 1, false, false, false, signal.reader()};
    QByteArray mixed;
    const auto result = renderPcmMixBlocks({source}, 0, 10416, [&](const QByteArray& value, QString*) { mixed += value; return true; }, cancelled);
    require(result.success && mixed.size() == 10416 * 4, "product mixer failed or duration changed");
    double energy = 0;
    for (int i = 1776; i < 9456; ++i) { const auto value = qFromLittleEndian<qint16>(mixed.constData() + i * 4) / 32768.0; energy += value * value; }
    require(std::sqrt(energy / 7680) < .25 / std::sqrt(2.0) * std::pow(10.0, -70.0 / 20), "product still uses unfiltered resampling");
    Signal transition(44100);
    for (qint64 frame = 0; frame < transition.format.frameCount; ++frame)
        transition.set(frame, frame < transition.format.frameCount / 2 ? -.95 : .95, 0);
    auto step = source; step.format = transition.format; step.sourceFrames = transition.format.frameCount;
    step.startMilliseconds = 0; step.readFrames = transition.reader();
    const auto overshoot = renderPcmMixBlocks({step}, 0, 9600, [](const QByteArray&, QString*) { return true; }, cancelled);
    require(overshoot.success && overshoot.peakBeforeClamp > 1 && overshoot.clippedSampleCount > 0,
        "filter overshoot silently clipped without peak/saturation warning");
    PcmResampler sampler(96000); std::vector<StereoSample> output;
    auto shortRead = [](qint64, qint64, QString*) { return QByteArray(1, '\0'); };
    require(!sampler.render(signal.format, signal.format.frameCount, 0, 1000, shortRead, cancelled, &output, &error) && output.empty(), "short input accepted");
    require(!sampler.render(signal.format, signal.format.frameCount, 0, 1000,
        [](qint64, qint64, QString*) -> QByteArray { throw std::runtime_error("read failed"); }, cancelled, &output, &error) && output.empty(), "reader exception leaked partial output");
    require(!sampler.render(signal.format, signal.format.frameCount, -1, 10, signal.reader(), cancelled, &output, &error)
        && !sampler.render(signal.format, signal.format.frameCount, 0, 48001, signal.reader(), cancelled, &output, &error), "invalid span accepted");
    cancelled.store(true);
    require(!sampler.render(signal.format, signal.format.frameCount, 0, 1000, signal.reader(), cancelled, &output, &error) && output.empty(), "pre-cancelled render published");
    cancelled.store(false); Signal longSignal(96000, 2, 16, 1000); longSignal.sine(1000);
    std::atomic_bool reading{false}; bool success = true;
    std::jthread worker([&] {
        success = sampler.render(longSignal.format, longSignal.format.frameCount, 0, 48000,
            [&](qint64 first, qint64 end, QString* error) { reading.store(true); return longSignal.reader()(first, end, error); }, cancelled, &output, &error);
    });
    while (!reading.load()) std::this_thread::yield();
    cancelled.store(true); worker.join(); require(!success && output.empty(), "in-flight cancellation published output");
    std::cout << "PASS actual mixer alias rejection/overshoot reporting, short/throwing reads, span bounds and pre/in-flight cancellation; no non-silent device playback\n";
}
}
int main(int argc, char** argv)
{
    QCoreApplication app(argc, argv);
    try { spectralQuality(); coordinatesAndBounds(); sourceHandleCoordinates(); productPathAndFailures(); }
    catch (const std::exception& error) { std::cerr << "FAIL " << error.what() << '\n'; return 1; }
    return 0;
}
