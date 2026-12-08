#include "sequencemotioninputplan.h"
#include <algorithm>

namespace sceneforge::project {
bool makeSequenceMotionInput(const EditSequenceDraft& sequence, const QString& clipId, const QString& effectId,
    const QList<SequenceVideoEffect>& effects, qint64 firstFrame, qint64 endFrame, EditSequenceDraft* output, QString* error)
{
    if (error) error->clear();
    if (!output || firstFrame < 0 || endFrame <= firstFrame || endFrame - firstFrame < 2 || endFrame - firstFrame > 10000) {
        if (error) *error = QStringLiteral("运动分析须选择 2–10000 个连续原素材帧。"); return false;
    }
    // 重新分析可选已有作用范围以外的帧；只扩展临时计划，不修改正式范围或删除关键帧。
    auto plannedEffects = effects;
    for (auto& effect : plannedEffects) if (effect.id == effectId) {
        effect.firstFrame = std::min(effect.firstFrame, firstFrame);
        effect.endFrame = std::max(effect.endFrame, endFrame);
    }
    EditSequenceDraft result, last;
    if (!makeSequenceEffectInputFrame(sequence, clipId, effectId, plannedEffects, firstFrame, &result, error)
        || !makeSequenceEffectInputFrame(sequence, clipId, effectId, plannedEffects, endFrame - 1, &last, error)) return false;
    result.videoTracks[0].clips[0].sourceOut = endFrame;
    if (!validateEditSequence(result, error)) return false;
    *output = std::move(result); return true;
}
}
