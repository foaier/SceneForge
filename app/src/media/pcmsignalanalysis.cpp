#include "pcmsignalanalysis.h"
#include "pcmsample.h"
#include <QFile>
#include <array>
#include <algorithm>
#include <cmath>
#include <limits>
#include <numbers>
#include <vector>

namespace sceneforge::media {
namespace {
struct Channel {
    double peak = 0, squares = 0, kWeightedSquares = 0;
    double truePeak = 0;
    std::array<double, 3> history{};
    qint64 seen = 0;
    qint64 fullScale = 0, overScale = 0, quietFrames = 0;
    qint64 firstFullScale = -1, firstOverScale = -1;
    qint64 quietStart = 0, quietRun = 0, longestStart = 0, longestRun = 0;
};
QVariant decibels(double value) { return value > 0 ? QVariant(20 * std::log10(value)) : QVariant(); }

struct Biquad {
    double b0 = 0, b1 = 0, b2 = 0, a1 = 0, a2 = 0;
    double z1 = 0, z2 = 0;
    double process(double input)
    {
        const auto output = b0 * input + z1;
        z1 = b1 * input - a1 * output + z2;
        z2 = b2 * input - a2 * output;
        return output;
    }
};

Biquad kWeightingShelf(int sampleRate)
{
    constexpr double frequency = 1681.974450955533;
    constexpr double gainDb = 3.999843853973347;
    constexpr double q = 0.7071752369554196;
    const auto vh = std::pow(10.0, gainDb / 20.0);
    const auto vb = std::pow(vh, 0.4996667741545416);
    const auto k = std::tan(std::numbers::pi * frequency / sampleRate);
    const auto a0 = 1.0 + k / q + k * k;
    return {
        (vh + vb * k / q + k * k) / a0,
        2.0 * (k * k - vh) / a0,
        (vh - vb * k / q + k * k) / a0,
        2.0 * (k * k - 1.0) / a0,
        (1.0 - k / q + k * k) / a0
    };
}

Biquad kWeightingHighPass(int sampleRate)
{
    constexpr double frequency = 38.13547087602444;
    constexpr double q = 0.5003270373238773;
    const auto w = 2.0 * std::numbers::pi * frequency / sampleRate;
    const auto cosine = std::cos(w);
    const auto alpha = std::sin(w) / (2.0 * q);
    const auto a0 = 1.0 + alpha;
    // BS.1770's RLB stage has a unit numerator, rather than a unity-gain
    // high-pass numerator. Normalizing it changes the measured loudness.
    return {1.0, -2.0, 1.0, -2.0 * cosine / a0, (1.0 - alpha) / a0};
}

double lufs(double meanSquare)
{
    return meanSquare > 0 ? -0.691 + 10.0 * std::log10(meanSquare) : -std::numeric_limits<double>::infinity();
}
}
namespace {
SignalAnalysisResult analyzePcmLayout(const QString& path, const WaveAudioInfo& actual,
    qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled, const std::function<void(int)>& progress)
{
    SignalAnalysisResult result;
    if (cancelled.load()) return result;
    if (!supportedPcmFormat(actual) || firstFrame < 0 || endFrame <= firstFrame || endFrame > actual.frameCount) {
        result.error = QStringLiteral("声音格式或片段范围与登记不一致，无法检查。"); return result;
    }
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || !file.seek(actual.dataOffset + firstFrame * actual.frameBytes)) {
        result.error = QStringLiteral("无法读取声音检查片段。"); return result;
    }
    const qint64 count = endFrame - firstFrame;
    const auto bytesPerSample = actual.bitsPerSample / 8;
    const auto precision = actual.validBitsPerSample ? actual.validBitsPerSample : actual.bitsPerSample;
    // 整数正负满幅不对称；浮点超过 ±1 的有效样本保留，不提前限幅。
    const double positiveRail = actual.floatingPoint ? 1 : 1 - std::ldexp(1.0, 1 - precision);
    std::array<Channel, 2> channels{};
    std::array<Biquad, 2> shelves{}, highPasses{};
    for (int channel = 0; channel < actual.channels; ++channel) {
        shelves[channel] = kWeightingShelf(actual.sampleRate);
        highPasses[channel] = kWeightingHighPass(actual.sampleRate);
    }
    // BS.1770 integrated loudness uses 400 ms blocks with 75% overlap.
    // Round absolute 100 ms endpoints up to samples; repeatedly rounding the
    // step would drift for rates such as 11025 Hz and lose the first block.
    const auto endpoint = [&](qint64 tenth) { return (qint64(actual.sampleRate) * tenth + 9) / 10; };
    const auto loudnessBlockFrames = endpoint(4);
    std::vector<double> loudnessRing(size_t(loudnessBlockFrames), 0.0);
    qint64 loudnessSeen = 0;
    qint64 loudnessTenth = 4;
    qint64 loudnessEnd = endpoint(loudnessTenth);
    // One ring of sample power plus one mean per complete 400 ms block.
    // Retain block means for the second (relative) gating pass.
    std::vector<double> loudnessBlocks;
    int lastProgress = -1;
    for (qint64 done = 0; done < count;) {
        if (cancelled.load()) return result;
        const auto frames = std::min<qint64>(actual.sampleRate, count - done);
        const auto block = file.read(frames * actual.frameBytes);
        if (block.size() != frames * actual.frameBytes) {
            result.error = QStringLiteral("声音检查读取不完整，未保留部分测量结果。"); return result;
        }
        for (qint64 frame = 0; frame < frames; ++frame) {
            if ((frame & 4095) == 0 && cancelled.load()) return result;
            double frameLoudnessPower = 0;
            for (int channel = 0; channel < actual.channels; ++channel) {
                double value = 0;
                if (!decodePcmSample(block.constData() + frame * actual.frameBytes + channel * bytesPerSample, actual, &value)) {
                    result.error = QStringLiteral("声音包含无效采样，未保留测量结果。"); return result;
                }
                auto& stats = channels[channel];
                stats.peak = std::max(stats.peak, std::abs(value)); stats.squares += value * value;
                const auto weighted = highPasses[channel].process(shelves[channel].process(value));
                const auto weightedPower = weighted * weighted;
                stats.kWeightedSquares += weightedPower;
                frameLoudnessPower += weightedPower;
                // Four-times oversampled cubic interpolation catches
                // inter-sample peaks that are absent from the stored samples.
                // Keep the last four finite samples so block boundaries do
                // not reset the true-peak estimate.
                stats.truePeak = std::max(stats.truePeak, std::abs(value));
                if (stats.seen >= 3) {
                    const auto p0 = stats.history[0], p1 = stats.history[1], p2 = stats.history[2], p3 = value;
                    for (const double t : {0.25, 0.5, 0.75}) {
                        const auto interpolated = .5 * (2 * p1 + (-p0 + p2) * t
                            + (2 * p0 - 5 * p1 + 4 * p2 - p3) * t * t
                            + (-p0 + 3 * p1 - 3 * p2 + p3) * t * t * t);
                        stats.truePeak = std::max(stats.truePeak, std::abs(interpolated));
                    }
                }
                stats.history[0] = stats.history[1]; stats.history[1] = stats.history[2];
                stats.history[2] = value; ++stats.seen;
                // 有效位深为 1 时正端点恰为零，静音不能被当作削波线索。
                const auto position = firstFrame + done + frame;
                if ((value > 0 && value >= positiveRail) || value <= -1) {
                    if (stats.firstFullScale < 0) stats.firstFullScale = position;
                    ++stats.fullScale;
                }
                if (value > 1 || value < -1) {
                    if (stats.firstOverScale < 0) stats.firstOverScale = position;
                    ++stats.overScale;
                }
                if (std::abs(value) <= .001) {
                    ++stats.quietFrames;
                    if (!stats.quietRun) stats.quietStart = position;
                    ++stats.quietRun;
                    if (stats.quietRun > stats.longestRun) { stats.longestRun = stats.quietRun; stats.longestStart = stats.quietStart; }
                } else stats.quietRun = 0;
            }
            const auto powerPosition = size_t(loudnessSeen % loudnessBlockFrames);
            loudnessRing[powerPosition] = frameLoudnessPower;
            ++loudnessSeen;
            if (loudnessSeen == loudnessEnd) {
                const auto start = endpoint(loudnessTenth - 4);
                double power = 0;
                for (auto sample = start; sample < loudnessEnd; ++sample)
                    power += loudnessRing[size_t(sample % loudnessBlockFrames)];
                loudnessBlocks.push_back(power / double(loudnessEnd - start));
                loudnessEnd = endpoint(++loudnessTenth);
            }
        }
        done += frames;
        const auto percent = int(done * 100 / count);
        if (percent != lastProgress && progress) { lastProgress = percent; progress(percent); }
    }
    if (cancelled.load()) return result;
    QVariantList measurements, findings;
    for (int index = 0; index < actual.channels; ++index) {
        const auto& stats = channels[index];
        const auto rms = std::sqrt(stats.squares / double(count));
        const auto kWeightedLufs = lufs(stats.kWeightedSquares / double(count));
        const auto label = actual.channels == 1 ? QStringLiteral("单声道") : index == 0 ? QStringLiteral("左声道") : QStringLiteral("右声道");
        const auto add = [&](const QString& rule, const QString& message) {
            findings.append(QVariantMap{{"rule", rule}, {"channel", index}, {"message", label + QStringLiteral("：") + message}});
        };
        if (stats.peak == 0) add("silent", QStringLiteral("所选片段全部为零采样，请试听核对是否缺少声音。"));
        else if (rms < std::pow(10.0, -50.0 / 20.0)) add("low_level", QStringLiteral("片段平均电平低于 -50 dBFS，可能难以听清；长停顿或弱环境声也会触发，请试听复核。"));
        if (stats.overScale) add("over_full_scale", QStringLiteral("存在超过 ±1 的浮点采样，整数设备输出可能限幅；请检查增益和混音。"));
        else if (stats.fullScale) add("full_scale", QStringLiteral("存在达到格式满幅的采样，可能发生削波；单凭峰值不能确定失真，请试听复核。"));
        if (stats.truePeak > 1 && !stats.overScale)
            add("true_peak", QStringLiteral("4×过采样真峰值超过 0 dBTP，整数设备输出可能发生码间削波；请检查增益。"));
        if (stats.peak != 0 && stats.longestRun >= actual.sampleRate)
            add("quiet_interval", QStringLiteral("存在至少 1 秒的连续低电平区间，可能是停顿或缺音；下方时间相对于原录音。"));
        measurements.append(QVariantMap{{"label", label}, {"peak", stats.peak}, {"rms", rms},
            {"kWeightedLufs", std::isfinite(kWeightedLufs) ? QVariant(kWeightedLufs) : QVariant()},
            {"truePeak", stats.truePeak}, {"truePeakDbtp", decibels(stats.truePeak)},
            {"peakDbfs", decibels(stats.peak)}, {"rmsDbfs", decibels(rms)}, {"fullScaleSamples", stats.fullScale},
            {"firstFullScaleFrame", stats.firstFullScale}, {"overScaleSamples", stats.overScale},
            {"firstOverScaleFrame", stats.firstOverScale}, {"quietFrames", stats.quietFrames},
            {"longestQuietStartFrame", stats.longestStart}, {"longestQuietFrames", stats.longestRun}});
    }
    double truePeak = 0;
    for (int index = 0; index < actual.channels; ++index) {
        truePeak = std::max(truePeak, channels[index].truePeak);
    }
    double absoluteGatedPower = 0;
    qint64 absoluteGatedBlocks = 0;
    for (const auto power : loudnessBlocks) {
        if (lufs(power) >= -70.0) { absoluteGatedPower += power; ++absoluteGatedBlocks; }
    }
    const auto absoluteGatedMean = absoluteGatedBlocks ? absoluteGatedPower / double(absoluteGatedBlocks) : 0.0;
    const auto relativeGate = absoluteGatedBlocks ? std::max(-70.0, lufs(absoluteGatedMean) - 10.0) : -70.0;
    double integratedPower = 0;
    qint64 integratedBlocks = 0;
    for (const auto power : loudnessBlocks) {
        if (lufs(power) >= relativeGate) { integratedPower += power; ++integratedBlocks; }
    }
    const auto integratedLufs = integratedBlocks ? QVariant(lufs(integratedPower / double(integratedBlocks))) : QVariant();
    result.report = {{"firstFrame", firstFrame}, {"endFrame", endFrame}, {"frameCount", count},
        {"sampleRate", actual.sampleRate}, {"channelCount", actual.channels}, {"channels", measurements}, {"findings", findings},
        {"integratedLufs", integratedLufs}, {"integratedLoudnessAvailable", integratedBlocks > 0},
        {"loudnessBlocks", integratedBlocks}, {"loudnessAbsoluteGateLufs", -70.0}, {"loudnessRelativeGateLufs", relativeGate},
        {"loudnessMethod", QStringLiteral("ITU-R BS.1770-4 / EBU R128 K-weighted 400 ms blocks, 75% overlap, -70 LUFS absolute and -10 LU relative gate; mono/stereo only")},
        {"truePeak", truePeak}, {"truePeakDbtp", decibels(truePeak)},
        {"truePeakMethod", QStringLiteral("4× cubic inter-sample estimate; requires human listening for final clipping judgment")},
        {"quietThresholdDbfs", -60}, {"lowLevelThresholdDbfs", -50}};
    result.success = true;
    return result;
}
}
SignalAnalysisResult analyzePcmSignal(const QString& path, const WaveAudioInfo& expected,
    qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled, const std::function<void(int)>& progress)
{
    SignalAnalysisResult result;
    if (cancelled.load()) return result;
    WaveAudioInfo actual;
    if (!probeWaveAudio(path, &actual, &result.error)) return result;
    if (actual != expected) { result.error = QStringLiteral("声音格式或片段范围与登记不一致，无法检查。"); return result; }
    return analyzePcmLayout(path, actual, firstFrame, endFrame, cancelled, progress);
}
SignalAnalysisResult analyzeRawPcmSignal(const QString& path, const WaveAudioInfo& format,
    const std::atomic_bool& cancelled, const std::function<void(int)>& progress)
{
    SignalAnalysisResult result;
    if (cancelled.load()) return result;
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly) || format.dataOffset != 0 || format.frameCount <= 0
        || format.dataBytes != format.frameCount * format.frameBytes || file.size() != format.dataBytes) {
        result.error = QStringLiteral("混音 PCM 的长度或布局与登记不符，无法检查。"); return result;
    }
    return analyzePcmLayout(path, format, 0, format.frameCount, cancelled, progress);
}
}
