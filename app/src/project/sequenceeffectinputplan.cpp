#include "sequenceeffectinputplan.h"
#include <algorithm>

namespace sceneforge::project {
bool makeSequenceEffectInputFrame(const EditSequenceDraft& sequence, const QString& clipId,
    const QString& effectId, const QList<SequenceVideoEffect>& pendingEffects, qint64 sourceFrame,
    EditSequenceDraft* output, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    if (!output || !validateEditSequence(sequence, error)) return false;
    for (const auto& track : sequence.videoTracks) for (const auto& original : track.clips) if (original.id == clipId) {
        if (!validateSequenceVideoEffects(pendingEffects, original.sourceFrameCount, error)) return false;
        const auto selected = std::find_if(pendingEffects.cbegin(), pendingEffects.cend(), [&](const auto& value) { return value.id == effectId; });
        if (selected == pendingEffects.cend()) return fail(QStringLiteral("所选效果已不存在，请重新读取。"));
        // 运动效果需查看丢失帧和重新分析的起点；参照读取不扩展已保存的作用范围。
        const bool motion = selected->kind == "stabilize" || selected->kind == "trackedMask";
        if (sourceFrame < 0 || sourceFrame >= original.sourceFrameCount
            || (!motion && (sourceFrame < selected->firstFrame || sourceFrame >= selected->endFrame)))
            return fail(QStringLiteral("参照帧须位于当前效果的原素材作用范围内。"));
        EditSequenceDraft reference;
        reference.sequenceId = sequence.sequenceId; reference.versionId = sequence.versionId; reference.revisionId = sequence.revisionId;
        reference.episodeId = sequence.episodeId; reference.name = sequence.name; reference.language = sequence.language;
        reference.width = sequence.width; reference.height = sequence.height; reference.frameRate = original.sourceRate;
        reference.sampleRate = sequence.sampleRate; reference.channels = sequence.channels;
        auto clip = original; clip.sourceIn = sourceFrame; clip.sourceOut = sourceFrame + 1; clip.startFrame = 0; clip.timelineFrames = 0;
        // 已选原生帧不能再次倒放／变速；移除时间线窗口、转场和多机位关系，保留来源身份。
        clip.timing.reset(); clip.window.reset(); clip.retime.reset(); clip.multicam.reset();
        clip.effects = QList<SequenceVideoEffect>(pendingEffects.cbegin(), selected);
        reference.videoTracks = {{track.id, track.name, true, {clip}}};
        if (!validateEditSequence(reference, error)) return false;
        *output = std::move(reference); return true;
    }
    return fail(QStringLiteral("所选画面片段已不存在，请重新读取。"));
}
}
