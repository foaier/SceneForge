#include "sequenceaudioautomationplan.h"
#include "sequencelocks.h"
#include <stdexcept>

namespace sceneforge::project {
bool planSequenceAudioAutomation(const EditSequenceDraft& source, const QString& targetId,
    const std::optional<media::AudioEnvelope>& envelope, EditSequenceDraft* output, QString* error,
    const std::optional<QList<SequenceAudioEffect>>& effects)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    if (!output || output == &source || !validateEditSequence(source,error))
        return fail(QStringLiteral("声音自动化需要有效版本和独立候选。"));
    if (envelope) {
        std::string failure;
        if (!media::validateAudioEnvelope(*envelope,&failure)) return fail(QString::fromStdString(failure));
    }
    if (effects && !validateSequenceAudioEffects(*effects,error)) return false;
    auto result = source;
    try {
        for (auto& track : result.audioTracks) {
            if (track.id == targetId) {
                if (source.lockedIds.contains(track.id)) return fail(QStringLiteral("声音轨已锁定，请先解锁。"));
                // 复用轨道的偏移由内容搬移计算，编辑参数不能改变时间基准。
                if (envelope && envelope->offsetSamples != (track.automation ? track.automation->offsetSamples : 0))
                    return fail(QStringLiteral("轨道时间基准已变化，请重新打开声音自动化。"));
                track.automation = envelope;
                if (effects) track.effects = *effects;
                if (!validateEditSequence(result,error) || !validateSequenceLockedEdit(source,result,error)) return false;
                *output = std::move(result); return true;
            }
            for (auto& clip : track.clips) if (clip.id == targetId) {
                if (source.lockedIds.contains(track.id) || source.lockedIds.contains(clip.id))
                    return fail(QStringLiteral("声音片段或所属轨道已锁定，请先解锁。"));
                if (!envelope) clip.automation.reset();
                else {
                    const auto anchor = clip.automation ? clip.automation->sourceAnchor : sequenceAudioSourceStart(clip);
                    clip.automation = SequenceAudioAutomation{anchor,*envelope};
                }
                if (!validateEditSequence(result,error) || !validateSequenceLockedEdit(source,result,error)) return false;
                *output = std::move(result); return true;
            }
        }
    } catch (const std::exception&) { return fail(QStringLiteral("声音自动化的时间基准超出支持范围。")); }
    return fail(QStringLiteral("所选声音轨或片段已不存在。"));
}
} // 命名空间 sceneforge::project
