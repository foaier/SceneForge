#pragma once

#include "editsequence.h"
#include "sequencevideotransition.h"
#include <optional>

namespace sceneforge::project {

struct SequenceTransitionWindow {
    QString trackId;
    qint64 firstFrame = 0, endFrame = 0;
    // 仅在渲染快照中延伸来源余量；正式片段、时长与其他内容保持不变。
    std::optional<SequenceVideoClip> left, right;
};

// 输入序列须已通过基本结构检查。引用失效或余量不足时返回具体原因，不复制素材边缘来补齐。
bool resolveSequenceTransitionWindow(const EditSequenceDraft& sequence, const SequenceVideoTransition& value,
                                     SequenceTransitionWindow* output, QString* error);

} // 命名空间 sceneforge::project
