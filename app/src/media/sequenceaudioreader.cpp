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
    for (const auto& track : sequence.audioTracks) for (const auto& clip : track.clips)
        end = std::max(end, clip.startSample + FrameTime::resampledLength(clip.sourceOut - clip.sourceIn, clip.sourceSampleRate, 48000));
    for (const auto& track : sequence.videoTracks) for (const auto& clip : track.clips)
        end = std::max(end, clock.sampleAt(clip.startFrame + clip.sourceOut - clip.sourceIn, 48000));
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
    if (!track.muted) for (const auto& clip : track.clips) {
        if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
        if (clip.muted) continue;
        const auto length = FrameTime::resampledLength(clip.sourceOut - clip.sourceIn, clip.sourceSampleRate, 48000);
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
        if (!it->second->render(source->audioFormat, clip.sourceOut - clip.sourceIn, begin - clip.startSample, end - begin,
            [&](qint64 first, qint64 last, QString* readError) {
                QByteArray bytes;
                if (!readWaveAudioFrames(source->audioPath, source->audioFormat, clip.sourceIn + first, clip.sourceIn + last,
                        &bytes, readError, maximumWaveFileLimit)) return QByteArray{};
                return bytes;
            }, cancelled, &samples, &failure)) return fail(failure);
        const double gain = std::pow(10.0, clip.gainDb / 20.0);
        for (qint64 i = begin; i < end; ++i) for (int channel = 0; channel < 2; ++channel) {
            const double value = result[static_cast<size_t>(i - firstSample)][channel]
                + samples[static_cast<size_t>(i - begin)][channel] * gain;
            if (!std::isfinite(value)) return fail(QStringLiteral("序列声音混合出现非有限采样。"));
            result[static_cast<size_t>(i - firstSample)][channel] = value;
        }
    }
    if (cancelled.load()) return fail(QStringLiteral("序列声音读取已取消。"));
    *output = std::move(result); return true;
}
} // 命名空间 sceneforge::media
