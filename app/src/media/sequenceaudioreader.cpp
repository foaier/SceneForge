#include "sequenceaudioreader.h"
#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace sceneforge::media {
SequenceAudioReader::SequenceAudioReader(std::shared_ptr<const SequenceRenderSnapshot> snapshot) : m_snapshot(std::move(snapshot))
{
    if (!m_snapshot || !validateSequenceRenderSnapshot(*m_snapshot, nullptr))
        throw std::invalid_argument("Invalid sequence render snapshot");
    std::vector<std::pair<qint64, qint64>> ranges;
    for (const auto& track : m_snapshot->sequence.audioTracks) if (!track.muted) for (const auto& clip : track.clips)
        if (!clip.muted && !clip.dialogueId.isEmpty()) ranges.emplace_back(clip.startSample,
            clip.startSample + project::sequenceAudioSampleCount(clip));
    std::sort(ranges.begin(), ranges.end());
    for (const auto& range : ranges) {
        if (!m_dialogueRanges.empty() && range.first <= m_dialogueRanges.back().second)
            m_dialogueRanges.back().second = std::max(m_dialogueRanges.back().second, range.second);
        else m_dialogueRanges.push_back(range);
    }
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
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || !m_snapshot || firstSample < 0 || sampleCount <= 0 || sampleCount > 48000
        || firstSample > 86400LL * 48000 - sampleCount) return fail(QStringLiteral("序列声音读取范围或准备状态无效。"));
    const auto& sequence = m_snapshot->sequence;
    if (trackIndex < 0 || trackIndex >= sequence.audioTracks.size()) return fail(QStringLiteral("序列声音轨已失效。"));
    if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
    std::vector<StereoSample> result(static_cast<size_t>(sampleCount), {0, 0});
    const auto& track = sequence.audioTracks[trackIndex];
    // 绝对采样位置决定包络，分块、跳读和重叠对白都不会重复衰减或重置过渡。
    std::vector<double> duckGain;
    if (!track.muted && std::any_of(track.clips.cbegin(), track.clips.cend(), [&](const auto& clip) {
        return !clip.muted && m_snapshot->duckedClipIds.contains(clip.id);
    })) {
        duckGain.assign(static_cast<size_t>(sampleCount), 1.0);
        constexpr qint64 ramp = 960; // 48 kHz 下前后各 20 ms，保持与单镜头混音一致。
        auto range = std::lower_bound(m_dialogueRanges.cbegin(), m_dialogueRanges.cend(), firstSample,
            [](const auto& item, qint64 sample) { return item.second + ramp <= sample; });
        for (; range != m_dialogueRanges.cend() && range->first - ramp < firstSample + sampleCount; ++range) {
            if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
            const auto begin = std::max(firstSample, range->first - ramp), end = std::min(firstSample + sampleCount, range->second + ramp);
            for (auto sample = begin; sample < end; ++sample) {
                const double amount = sample < range->first ? double(sample - range->first + ramp) / ramp
                    : sample >= range->second ? double(range->second + ramp - sample) / ramp : 1.0;
                auto& gain = duckGain[static_cast<size_t>(sample - firstSample)];
                gain = std::min(gain, 1.0 - .75 * amount);
            }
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
        const bool ducked = m_snapshot->duckedClipIds.contains(clip.id);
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
