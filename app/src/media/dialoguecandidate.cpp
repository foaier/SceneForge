#include "dialoguecandidate.h"
#include "../project/dialogueaudio.h"

namespace sceneforge::media {
bool decodeDialogueCandidate(const QVariantMap& candidate, project::DialogueAudioDraft* audio, QString* error)
{
    auto record = candidate;
    for (const auto& key : {"stale", "shotMissing", "durationMilliseconds", "clipStartSeconds", "clipEndSeconds",
                           "asset", "fileMissing", "voiceSelectionStatus"}) record.remove(key);
    // 仅排除已知展示字段，未知持久字段仍交由严格解析拒绝。
    return project::decodeDialogueAudio(record, audio, error);
}
}
