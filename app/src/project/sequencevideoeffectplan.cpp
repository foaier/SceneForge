#include "sequencevideoeffectplan.h"
#include "sequencelocks.h"

namespace sceneforge::project {
bool planSequenceVideoEffects(const EditSequenceDraft& sequence, const QString& clipId,
    const QList<SequenceVideoEffect>& effects, EditSequenceDraft* output, QString* error)
{
    if (error) error->clear();
    if (!output || !validateEditSequence(sequence, error)) return false;
    auto result = sequence;
    for (auto& track : result.videoTracks) for (auto& clip : track.clips) if (clip.id == clipId) {
        clip.effects = effects;
        if (!validateEditSequence(result, error) || !validateSequenceLockedEdit(sequence, result, error)) return false;
        *output = std::move(result); return true;
    }
    if (error) *error = QStringLiteral("所选画面片段已不存在，请重新读取。");
    return false;
}
} // 命名空间 sceneforge::project
