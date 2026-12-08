#pragma once
#include "editsequence.h"

namespace sceneforge::project {
// 分割或覆盖后将转场保留在原来的外缘；被删除的边缘显式移除对应转场。
void remapSequenceTransitionEdges(EditSequenceDraft* sequence, const QString& previous,
    const QString& first, const QString& last, QStringList* notices);
// 编辑可使原有转场失效，预览必须解释原因，允许用户随后逐项修复或关闭。
void appendSequenceTransitionNotices(const EditSequenceDraft& sequence, QStringList* notices);
}
