#include "pcmmixrenderer.h"
#include "pcmresampler.h"
#include "pcmsample.h"
#include <QtEndian>
#include <algorithm>
#include <cmath>
#include <vector>
#include <map>

namespace sceneforge::media {
namespace {
qint64 first(const PcmMixSource& source) { return source.startMilliseconds * pcmMixSampleRate / 1000; }
qint64 end(const PcmMixSource& source)
{ return first(source) + (source.sourceFrames * pcmMixSampleRate + source.format.sampleRate - 1) / source.format.sampleRate; }
}
qint64 pcmMixDurationFrames(const QList<PcmMixSource>& sources, QString* error)
{
    if (sources.isEmpty() || sources.size() > 64) { *error = QStringLiteral("混音需要 1–64 个片段。"); return -1; }
    qint64 frames = 0;
    for (const auto& source : sources) {
        const auto& f = source.format;
        if (!supportedPcmFormat(f)
            || source.sourceFrames <= 0 || source.sourceFrames > 512LL * 1024 * 1024 / f.frameBytes
            || source.startMilliseconds < 0 || source.startMilliseconds > 86400000
            || !std::isfinite(source.gain) || source.gain < 0 || source.gain > 4 || !source.readFrames) {
            *error = QStringLiteral("混音片段格式、音量、位置或读取器无效。"); return -1;
        }
        frames = std::max(frames, end(source));
    }
    return frames;
}
PcmMixResult renderPcmMixBlocks(const QList<PcmMixSource>& sources, qint64 firstFrame, qint64 endFrame,
    const std::function<bool(const QByteArray&, QString*)>& writeBlock, const std::atomic_bool& cancelled,
    double duckGain, int duckRampMilliseconds, int blockFrames, bool adaptiveDialoguePriority)
{
    PcmMixResult result;
    const auto stop = [&] {
        if (!cancelled.load()) return false;
        result.cancelled = true; result.error = QStringLiteral("混音已取消，未完成的输出不可采用。"); return true;
    };
    if (stop()) return result;
    const auto totalFrames = pcmMixDurationFrames(sources, &result.error);
    if (totalFrames < 0) return result;
    if (firstFrame < 0 || endFrame <= firstFrame || endFrame > totalFrames || endFrame - firstFrame > maximumMixOutputBytes / 4
        || !writeBlock || blockFrames < 1 || blockFrames > 48000 || !std::isfinite(duckGain) || duckGain < 0 || duckGain > 1
        || duckRampMilliseconds < 0 || duckRampMilliseconds > 1000) {
        result.error = QStringLiteral("混音起止范围或参数无效，单次输出最多 2 GiB PCM。"); return result;
    }
    QList<QPair<qint64, qint64>> dialogueRanges;
    for (const auto& source : sources) if (source.dialogue && !source.muted && source.gain > 0) dialogueRanges.append({first(source), end(source)});
    const qint64 ramp = qint64(duckRampMilliseconds) * pcmMixSampleRate / 1000;
    double energy = 0;
    try {
        std::map<int, PcmResampler> resamplers;
        for (const auto& source : sources) {
            if (stop()) return result;
            if (!source.muted && source.gain > 0) resamplers.try_emplace(source.format.sampleRate, source.format.sampleRate);
        }
        double sidechainAmount = 0;
        const double sidechainStep = ramp > 0 ? 1.0 / double(ramp) : 1.0;
        for (qint64 position = firstFrame; position < endFrame; position += blockFrames) {
            if (stop()) return result;
            const auto count = std::min(qint64(blockFrames), endFrame - position);
            std::vector<double> mixed(size_t(count * 2), 0), duck(size_t(count), 0);
            std::vector<int> active(size_t(count), 0);
            struct BlockSource { const PcmMixSource* source; qint64 begin; std::vector<StereoSample> samples; };
            std::vector<BlockSource> decoded;
            decoded.reserve(static_cast<size_t>(sources.size()));
            for (const auto& source : sources) {
                if (stop()) return result;
                if (source.muted || source.gain == 0) continue;
                const auto sourceStart = first(source), begin = std::max(position, sourceStart), limit = std::min(position + count, end(source));
                if (limit <= begin) continue;
                BlockSource item{&source, begin, {}};
                if (!resamplers.at(source.format.sampleRate).render(source.format, source.sourceFrames,
                    begin - sourceStart, limit - begin, source.readFrames, cancelled, &item.samples, &result.error)) {
                    stop(); return result;
                }
                decoded.push_back(std::move(item));
            }
            for (qint64 i = 0; i < count; ++i) {
                const auto frame = position + i;
                if (adaptiveDialoguePriority) {
                    double level = 0;
                    for (const auto& item : decoded) if (item.source->dialogue) {
                        const auto index = frame - item.begin;
                        if (index >= 0 && index < qint64(item.samples.size())) {
                            const auto& sample = item.samples[static_cast<size_t>(index)];
                            level = std::max(level, std::max(std::abs(sample[0]), std::abs(sample[1])) * item.source->gain);
                        }
                    }
                    result.dialoguePeak = std::max(result.dialoguePeak, level);
                    // A level gate prevents room tone from constantly lowering
                    // music.  The upper knee is deliberately bounded and is
                    // reported as a signal based priority, not speech recognition.
                    constexpr double gate = 0.015848931924611134; // -36 dBFS
                    constexpr double knee = 0.25;
                    const auto levelAmount = std::clamp((level - gate) / (knee - gate), 0.0, 1.0);
                    if (levelAmount > sidechainAmount)
                        sidechainAmount = std::min(levelAmount, sidechainAmount + sidechainStep);
                    else
                        sidechainAmount = std::max(levelAmount, sidechainAmount - sidechainStep);
                    duck[size_t(i)] = sidechainAmount;
                } else for (const auto& range : dialogueRanges) {
                    double amount = 0;
                    if (frame >= range.first && frame < range.second) amount = 1;
                    else if (ramp > 0 && frame < range.first && frame >= range.first - ramp) amount = double(frame - (range.first - ramp)) / ramp;
                    else if (ramp > 0 && frame >= range.second && frame < range.second + ramp) amount = 1 - double(frame - range.second) / ramp;
                    duck[size_t(i)] = std::max(duck[size_t(i)], amount);
                }
            }
            for (const auto& item : decoded) {
                const auto& source = *item.source;
                for (qint64 frame = item.begin; frame < std::min(position + count, end(source)); ++frame) {
                    if ((frame & 1023) == 0 && stop()) return result;
                    const auto index = size_t(frame - position);
                    ++active[index];
                    const auto gain = source.gain * (source.duckForDialogue && !source.dialogue ? 1 - (1 - duckGain) * duck[index] : 1);
                    for (int channel = 0; channel < 2; ++channel) {
                        const auto value = item.samples[size_t(frame - item.begin)][size_t(channel)];
                        mixed[index * 2 + channel] += value * gain;
                    }
                    if (source.duckForDialogue && !source.dialogue && duck[index] > 0) ++result.dialoguePriorityFrames;
                }
            }
            QByteArray output(count * 4, Qt::Uninitialized);
            for (qint64 i = 0; i < count; ++i) {
                result.overlapFrameCount += active[size_t(i)] > 1;
                for (int channel = 0; channel < 2; ++channel) {
                    const auto value = mixed[size_t(i * 2 + channel)];
                    result.peakBeforeClamp = std::max(result.peakBeforeClamp, std::abs(value));
                    result.clippedSampleCount += value < -1 || value > 32767.0 / 32768.0;
                    const auto encoded = qint16(std::llround(std::clamp(value, -1.0, 32767.0 / 32768.0) * 32768));
                    qToLittleEndian<qint16>(encoded, output.data() + i * 4 + channel * 2);
                    result.silentOutput = result.silentOutput && encoded == 0;
                    const double normalized = encoded / 32768.0; energy += normalized * normalized;
                }
            }
            if (stop()) return result;
            if (!writeBlock(output, &result.error)) { if (result.error.isEmpty()) result.error = QStringLiteral("混音输出写入失败。"); return result; }
        }
    } catch (...) { result.error = QStringLiteral("混音读取、运算或写入异常，结果未完成。"); return result; }
    if (stop()) return result;
    result.format = {2, pcmMixSampleRate, 16, 4, endFrame - firstFrame, 0, (endFrame - firstFrame) * 4};
    result.rmsAfterClamp = std::sqrt(energy / (result.format.frameCount * 2));
    result.adaptiveDialoguePriority = adaptiveDialoguePriority;
    result.success = true; return result;
}
} // 命名空间 sceneforge::media
