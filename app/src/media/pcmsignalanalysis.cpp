#include "pcmsignalanalysis.h"
#include "pcmsample.h"
#include <QFile>
#include <array>
#include <algorithm>
#include <cmath>

namespace sceneforge::media {
namespace {
struct Channel {
    double peak = 0, squares = 0;
    qint64 fullScale = 0, overScale = 0, quietFrames = 0;
    qint64 quietStart = 0, quietRun = 0, longestStart = 0, longestRun = 0;
};
QVariant decibels(double value) { return value > 0 ? QVariant(20 * std::log10(value)) : QVariant(); }
}
SignalAnalysisResult analyzePcmSignal(const QString& path, const WaveAudioInfo& expected,
    qint64 firstFrame, qint64 endFrame, const std::atomic_bool& cancelled, const std::function<void(int)>& progress)
{
    SignalAnalysisResult result;
    if (cancelled.load()) return result;
    WaveAudioInfo actual;
    if (!probeWaveAudio(path, &actual, &result.error)) return result;
    if (!supportedPcmFormat(actual) || actual != expected || firstFrame < 0 || endFrame <= firstFrame || endFrame > actual.frameCount) {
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
            for (int channel = 0; channel < actual.channels; ++channel) {
                double value = 0;
                if (!decodePcmSample(block.constData() + frame * actual.frameBytes + channel * bytesPerSample, actual, &value)) {
                    result.error = QStringLiteral("声音包含无效采样，未保留测量结果。"); return result;
                }
                auto& stats = channels[channel];
                stats.peak = std::max(stats.peak, std::abs(value)); stats.squares += value * value;
                // 有效位深为 1 时正端点恰为零，静音不能被当作削波线索。
                stats.fullScale += (value > 0 && value >= positiveRail) || value <= -1;
                stats.overScale += value > 1 || value < -1;
                if (std::abs(value) <= .001) {
                    ++stats.quietFrames;
                    if (!stats.quietRun) stats.quietStart = firstFrame + done + frame;
                    ++stats.quietRun;
                    if (stats.quietRun > stats.longestRun) { stats.longestRun = stats.quietRun; stats.longestStart = stats.quietStart; }
                } else stats.quietRun = 0;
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
        const auto label = actual.channels == 1 ? QStringLiteral("单声道") : index == 0 ? QStringLiteral("左声道") : QStringLiteral("右声道");
        const auto add = [&](const QString& rule, const QString& message) {
            findings.append(QVariantMap{{"rule", rule}, {"channel", index}, {"message", label + QStringLiteral("：") + message}});
        };
        if (stats.peak == 0) add("silent", QStringLiteral("所选片段全部为零采样，请试听核对是否缺少声音。"));
        else if (rms < std::pow(10.0, -50.0 / 20.0)) add("low_level", QStringLiteral("片段平均电平低于 -50 dBFS，可能难以听清；长停顿或弱环境声也会触发，请试听复核。"));
        if (stats.overScale) add("over_full_scale", QStringLiteral("存在超过 ±1 的浮点采样，整数设备输出可能限幅；请检查增益和混音。"));
        else if (stats.fullScale) add("full_scale", QStringLiteral("存在达到格式满幅的采样，可能发生削波；单凭峰值不能确定失真，请试听复核。"));
        if (stats.peak != 0 && stats.longestRun >= actual.sampleRate)
            add("quiet_interval", QStringLiteral("存在至少 1 秒的连续低电平区间，可能是停顿或缺音；下方时间相对于原录音。"));
        measurements.append(QVariantMap{{"label", label}, {"peak", stats.peak}, {"rms", rms},
            {"peakDbfs", decibels(stats.peak)}, {"rmsDbfs", decibels(rms)}, {"fullScaleSamples", stats.fullScale},
            {"overScaleSamples", stats.overScale}, {"quietFrames", stats.quietFrames},
            {"longestQuietStartFrame", stats.longestStart}, {"longestQuietFrames", stats.longestRun}});
    }
    result.report = {{"firstFrame", firstFrame}, {"endFrame", endFrame}, {"frameCount", count},
        {"sampleRate", actual.sampleRate}, {"channelCount", actual.channels}, {"channels", measurements}, {"findings", findings},
        {"quietThresholdDbfs", -60}, {"lowLevelThresholdDbfs", -50}};
    result.success = true;
    return result;
}
}
