#pragma once
#include "../media/audioenvelope.h"
#include "../media/frameboundary.h"
#include <QString>

namespace sceneforge::project {
struct SequenceAudioClip;

// 固定原素材的精确时间零点，裁剪、滑移和重新设置源入点都从同一依据计算。
struct SequenceAudioAutomation {
    media::FrameBoundary sourceAnchor;
    media::AudioEnvelope envelope;
    bool operator==(const SequenceAudioAutomation&) const = default;
};

media::FrameBoundary sequenceAudioSourceStart(const SequenceAudioClip& clip);
bool validateSequenceAudioAutomation(const SequenceAudioClip& clip, QString* error);
// clipLocalSample 以当前片段的可见入点为零；输出仍保留浮点余量。
bool renderSequenceAudioAutomation(const SequenceAudioClip& clip, qint64 clipLocalSample,
    qint64 count, const std::atomic_bool& cancelled, std::vector<std::array<double,2>>* output, QString* error);
} // 命名空间 sceneforge::project
