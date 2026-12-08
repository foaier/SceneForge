#pragma once
#include "editsequence.h"

namespace sceneforge::project {
struct SequenceSyncRequest {
    QString operation, groupId, name, referenceId;
    QStringList memberIds;
};
struct SequenceSyncPlan {
    EditSequenceDraft sequence;
    QStringList notices;
};
// 基准只由明确确认建立；恢复同步只平移内容，不改源入出点或时长。
bool planSequenceSynchronization(const EditSequenceDraft& sequence, const SequenceSyncRequest& request,
    SequenceSyncPlan* output, QString* error);
}
