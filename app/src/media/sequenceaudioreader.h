#pragma once
#include "sequencerendersnapshot.h"
#include "pcmresampler.h"
#include <map>

namespace sceneforge::media {
// 后台单线程读取器；绝对输出采样位置独立于视频帧，任意顺序读取结果相同。
class SequenceAudioReader final {
public:
    explicit SequenceAudioReader(std::shared_ptr<const SequenceRenderSnapshot> snapshot);
    qint64 lengthSamples() const;
    bool readTrack(int trackIndex, qint64 firstSample, qint64 sampleCount, const std::atomic_bool& cancelled,
        std::vector<StereoSample>* output, QString* error);
private:
    bool readTrackInternal(int trackIndex, qint64 firstSample, qint64 sampleCount,
        const std::atomic_bool& cancelled, std::vector<StereoSample>* output, QString* error,
        bool applyDialoguePriority);
    std::shared_ptr<const SequenceRenderSnapshot> m_snapshot;
    std::map<int, std::shared_ptr<PcmResampler>> m_resamplers;
};
} // 命名空间 sceneforge::media
