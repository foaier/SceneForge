#pragma once
#include "editsequence.h"

namespace sceneforge::project {
// 候选仅更新选定片段的效果；先校验锁与全部范围，失败不覆盖接收对象。
bool planSequenceVideoEffects(const EditSequenceDraft& sequence, const QString& clipId,
    const QList<SequenceVideoEffect>& effects, EditSequenceDraft* output, QString* error);
} // 命名空间 sceneforge::project
