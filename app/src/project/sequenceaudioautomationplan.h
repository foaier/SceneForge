#pragma once
#include "editsequence.h"

namespace sceneforge::project {
// 候选只修改所选片段或轨道；调用方审核差异后统一提交版本事务。
bool planSequenceAudioAutomation(const EditSequenceDraft& source, const QString& targetId,
    const std::optional<media::AudioEnvelope>& envelope, EditSequenceDraft* output, QString* error,
    const std::optional<QList<SequenceAudioEffect>>& effects = std::nullopt);
}
