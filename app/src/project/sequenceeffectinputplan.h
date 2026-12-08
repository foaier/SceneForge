#pragma once
#include "editsequence.h"

namespace sceneforge::project {
// 为轮廓／取色参照建立只读单帧序列：使用原素材坐标，只应用所选效果之前的效果。
// 结果不可作为正式剪辑保存；调用方仍须核验真实原件、版本与兼容限制。
bool makeSequenceEffectInputFrame(const EditSequenceDraft& sequence, const QString& clipId,
    const QString& effectId, const QList<SequenceVideoEffect>& pendingEffects, qint64 sourceFrame,
    EditSequenceDraft* output, QString* error);
}
