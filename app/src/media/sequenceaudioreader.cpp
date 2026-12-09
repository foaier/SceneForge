#include "sequenceaudioreader.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::media {
SequenceAudioReader::SequenceAudioReader(std::shared_ptr<const SequenceRenderSnapshot> snapshot) : m_snapshot(std::move(snapshot))
{
    if (!m_snapshot || !validateSequenceRenderSnapshot(*m_snapshot, nullptr))
        throw std::invalid_argument("Invalid sequence render snapshot");
}
qint64 SequenceAudioReader::lengthSamples() const
{
    if (!m_snapshot) return 0;
    const auto& sequence = m_snapshot->sequence; const FrameTime clock(sequence.frameRate);
    qint64 end = 0;
    for (const auto& binding : sequence.subtitleBindings)
        end = std::max(end,binding.startSample+(binding.sourceOutMilliseconds-binding.sourceInMilliseconds)*48);
    for (const auto& track : sequence.graphicTracks) for (const auto& clip : track.clips)
        end = std::max<qint64>(end, clock.sampleAt(frameAtBoundary(clip.end, sequence.frameRate), 48000));
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips)
        end = std::max(end, clip.startSample + project::sequenceAudioSampleCount(clip));
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
        end = std::max(end, clock.sampleAt(clip.startFrame + project::sequenceVideoFrameCount(clip, sequence.frameRate), 48000));
    return end;
}
bool SequenceAudioReader::readTrack(int trackIndex, qint64 firstSample, qint64 sampleCount,
    const std::atomic_bool& cancelled, std::vector<StereoSample>* output, QString* error)
{
    return readTrackInternal(trackIndex, firstSample, sampleCount, cancelled, output, error, true);
}
bool SequenceAudioReader::readTrackInternal(int trackIndex, qint64 firstSample, qint64 sampleCount,
    const std::atomic_bool& cancelled, std::vector<StereoSample>* output, QString* error,
    bool applyDialoguePriority)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || !m_snapshot || firstSample < 0 || sampleCount <= 0
        || sampleCount > (applyDialoguePriority ? 48000 : 50000)
        || firstSample > 86400LL * 48000 - sampleCount) return fail(QStringLiteral("序列声音读取范围或准备状态无效。"));
    const auto& sequence = m_snapshot->sequence;
    if (trackIndex < 0 || trackIndex >= sequence.audioTracks.size()) return fail(QStringLiteral("序列声音轨已失效。"));
    if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
    std::vector<StereoSample> result(static_cast<size_t>(sampleCount), {0, 0});
    const auto& track = sequence.audioTracks[trackIndex];
    // 对白优先使用实际对白 PCM 电平，而不是只按对白片段时间段避让。为了让
    // 任意顺序读取与连续读取完全一致，20 ms 起落过渡用当前块的目标电平前缀和
    // 计算，不依赖上一次 readTrack 调用留下的状态。
    std::vector<double> duckGain;
    if (applyDialoguePriority && !track.muted && std::any_of(track.clips.cbegin(), track.clips.cend(), [&](const auto& clip) {
        return !clip.muted && m_snapshot->duckedClipIds.contains(clip.id);
    })) {
        constexpr qint64 ramp = 960; // 20 ms at 48 kHz
        const qint64 expandedFirst = std::max<qint64>(0, firstSample - ramp);
        const qint64 expandedCount = sampleCount + (firstSample - expandedFirst) + ramp;
        std::vector<StereoSample> dialogue(static_cast<size_t>(expandedCount), {0, 0});
        for (int dialogueTrack = 0; dialogueTrack < sequence.audioTracks.size(); ++dialogueTrack) {
            const auto& candidate = sequence.audioTracks[dialogueTrack];
            if (candidate.muted) continue;
            bool hasDialogue = false;
            for (const auto& clip : candidate.clips)
                if (!clip.muted && !clip.dialogueId.isEmpty()) { hasDialogue = true; break; }
            if (!hasDialogue) continue;
            std::vector<StereoSample> block;
            if (!readTrackInternal(dialogueTrack, expandedFirst, expandedCount, cancelled, &block, error, false)) return false;
            for (size_t i = 0; i < dialogue.size(); ++i) {
                dialogue[i][0] += block[i][0]; dialogue[i][1] += block[i][1];
                if (!std::isfinite(dialogue[i][0]) || !std::isfinite(dialogue[i][1]))
                    return fail(QStringLiteral("对白侧链电平出现非有限采样。"));
            }
        }
        constexpr double gate = 0.015848931924611134; // -36 dBFS
        constexpr double knee = 0.25; // -12 dBFS
        std::vector<double> target(static_cast<size_t>(expandedCount), 0.0);
        std::vector<double> prefix(static_cast<size_t>(expandedCount + 1), 0.0), weighted(static_cast<size_t>(expandedCount + 1), 0.0);
        for (qint64 i = 0; i < expandedCount; ++i) {
            const auto level = std::max(std::abs(dialogue[static_cast<size_t>(i)][0]),
                std::abs(dialogue[static_cast<size_t>(i)][1]));
            target[static_cast<size_t>(i)] = std::clamp((level - gate) / (knee - gate), 0.0, 1.0);
            prefix[static_cast<size_t>(i + 1)] = prefix[static_cast<size_t>(i)] + target[static_cast<size_t>(i)];
            weighted[static_cast<size_t>(i + 1)] = weighted[static_cast<size_t>(i)] + target[static_cast<size_t>(i)] * double(i);
        }
        duckGain.resize(static_cast<size_t>(sampleCount), 1.0);
        for (qint64 i = 0; i < sampleCount; ++i) {
            if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
            const qint64 k = i + firstSample - expandedFirst;
            const auto sumRange = [&](qint64 begin, qint64 end) {
                if (begin >= end) return 0.0;
                begin = std::max<qint64>(0, begin); end = std::min(expandedCount, end);
                return prefix[static_cast<size_t>(end)] - prefix[static_cast<size_t>(begin)];
            };
            const auto weightedRange = [&](qint64 begin, qint64 end) {
                if (begin >= end) return 0.0;
                begin = std::max<qint64>(0, begin); end = std::min(expandedCount, end);
                return weighted[static_cast<size_t>(end)] - weighted[static_cast<size_t>(begin)];
            };
            // 对称三角窗保留实际对白电平，并在前后各约 20 ms 内平滑起落；
            // 扩展读取范围使单采样、分块和跳读使用同一绝对侧链上下文。
            const qint64 leftBegin = k - ramp, leftEnd = k + 1;
            const qint64 rightBegin = k + 1, rightEnd = k + ramp + 1;
            const auto leftSum = (weightedRange(leftBegin, leftEnd) - double(leftBegin - 1) * sumRange(leftBegin, leftEnd));
            const auto rightSum = (double(rightEnd) * sumRange(rightBegin, rightEnd) - weightedRange(rightBegin, rightEnd));
            // Use the actual active side-chain samples as a bounded window.
            // Normalize by active weight so a constant dialogue level reaches
            // the configured attenuation even when the 20 ms window straddles
            // silence at a clip boundary.
            const auto activeWeight = sumRange(leftBegin, leftEnd) + sumRange(rightBegin, rightEnd);
            const auto amount = activeWeight > 1e-12
                ? std::clamp((leftSum + rightSum) / (double(ramp + 1) * activeWeight), 0.0, 1.0)
                : 0.0;
            duckGain[static_cast<size_t>(i)] = 1.0 - .75 * amount;
        }
    }
    if (!track.muted) for (const auto& clip : track.clips) {
        if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
        if (clip.muted) continue;
        const auto length = project::sequenceAudioSampleCount(clip);
        const qint64 begin = std::max(firstSample, clip.startSample), end = std::min(firstSample + sampleCount, clip.startSample + length);
        if (begin >= end) continue;
        const auto* source = findSequenceRenderSource(*m_snapshot, clip.source.assetId, clip.source.streamIndex);
        if (!source || source->probe.revisionId != clip.source.probeRevisionId)
            return fail(QStringLiteral("声音片段的实际缓存来源已失效。"));
        auto it = m_resamplers.find(clip.sourceSampleRate);
        if (it == m_resamplers.end()) {
            // 相位表只保留有限种采样率；逐片段读取，不按片段数无限分配表。
            if (m_resamplers.size() >= 8) m_resamplers.erase(m_resamplers.begin());
            it = m_resamplers.emplace(clip.sourceSampleRate, std::make_shared<PcmResampler>(clip.sourceSampleRate)).first;
        }
        std::vector<StereoSample> samples; QString failure;
        const bool handles = clip.window && clip.window->sourceHandles;
        const auto read = [&](qint64 first, qint64 last, QString* readError) {
                QByteArray bytes;
                const auto origin = handles ? 0 : clip.sourceIn;
                if (!readWaveAudioFrames(source->audioPath, source->audioFormat, origin + first, origin + last,
                        &bytes, readError, maximumWaveFileLimit)) return QByteArray{};
                return bytes;
            };
        const auto first = (clip.window ? clip.window->first : 0) + begin - clip.startSample;
        const bool rendered = handles ? it->second->renderFromSource(source->audioFormat, clip.sourceSampleCount, clip.sourceIn,
            first, end - begin, read, cancelled, &samples, &failure)
            : it->second->render(source->audioFormat, clip.sourceOut - clip.sourceIn, first, end - begin, read, cancelled, &samples, &failure);
        if (!rendered) return fail(failure);
        std::vector<StereoSample> automation;
        if (clip.automation && !project::renderSequenceAudioAutomation(clip,begin-clip.startSample,end-begin,cancelled,&automation,&failure))
            return fail(failure);
        const double gain = std::pow(10.0, clip.gainDb / 20.0);
        const bool ducked = applyDialoguePriority && m_snapshot->duckedClipIds.contains(clip.id);
        for (qint64 i = begin; i < end; ++i) for (int channel = 0; channel < 2; ++channel) {
            const double value = result[static_cast<size_t>(i - firstSample)][channel]
                + samples[static_cast<size_t>(i - begin)][channel] * gain
                    * (clip.automation ? automation[static_cast<size_t>(i-begin)][channel] : 1.0)
                    * (ducked ? duckGain[static_cast<size_t>(i - firstSample)] : 1.0);
            if (!std::isfinite(value)) return fail(QStringLiteral("序列声音混合出现非有限采样。"));
            result[static_cast<size_t>(i - firstSample)][channel] = value;
        }
    }
    if (track.automation && !track.muted) {
        std::vector<StereoSample> gains; std::string failure;
        if (!renderAudioEnvelope(*track.automation,firstSample,sampleCount,cancelled,&gains,&failure)) return fail(QString::fromStdString(failure));
        for (std::size_t i = 0; i < result.size(); ++i) for (int channel = 0; channel < 2; ++channel) {
            result[i][channel] *= gains[i][channel];
            if (!std::isfinite(result[i][channel])) return fail(QStringLiteral("轨道自动化产生非有限声音采样。"));
        }
    }
    if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
