#pragma once
#include <QVariantMap>

namespace sceneforge::project { struct DialogueAudioDraft; }
namespace sceneforge::media {
// 从候选界面快照还原音频记录，派生提示不参与持久格式解析。
bool decodeDialogueCandidate(const QVariantMap& candidate, project::DialogueAudioDraft* audio, QString* error);
}
