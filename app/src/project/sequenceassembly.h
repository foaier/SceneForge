#pragma once
#include "editsequence.h"

namespace sceneforge::project {
struct SequenceAssemblyRequest {
    QString operation, sourceId, targetTrackId, targetId;
    qint64 sourceOffset = 0, length = 0, position = 0;
    bool preserveDuration = false;
    // 插入时可额外让位的轨道或字幕关联；目标轨道始终包含，不重复填写。
    QStringList rippleIds;
};
struct SequenceAssemblyPlan {
    EditSequenceDraft sequence;
    QStringList notices;
    // 返回本次放入的确定身份，调用方不按时间或来源猜测新片段。
    QString placedClipId;
};
bool planSequenceAssembly(const EditSequenceDraft& source, const SequenceAssemblyRequest& request,
    SequenceAssemblyPlan* output, QString* error);
}
