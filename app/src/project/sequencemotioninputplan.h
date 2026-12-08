#pragma once
#include "sequenceeffectinputplan.h"

namespace sceneforge::project {
// 仅包含所选效果之前的原素材帧范围；不重复应用时间线变速、转场、声音或其他轨道。
bool makeSequenceMotionInput(const EditSequenceDraft& sequence, const QString& clipId, const QString& effectId,
    const QList<SequenceVideoEffect>& effects, qint64 firstFrame, qint64 endFrame, EditSequenceDraft* output, QString* error);
}
