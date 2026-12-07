#pragma once
#include "projectdraft.h"

namespace sceneforge::project {
struct SequenceSourceChoice {
    QString key, label, shotId, dialogueId, soundCueId, candidateId;
    MediaAssetDraft asset;
    qint64 sourceIn = 0, sourceOut = -1;
};
// 只列出本集/本语言已采用候选或独立素材；不能把其他语言的候选伪装为独立录音。
QList<SequenceSourceChoice> sequenceSourceChoices(const ProjectDraft& draft,
    const EditSequenceDraft& sequence, const QString& mediaType);
} // 命名空间 sceneforge::project
