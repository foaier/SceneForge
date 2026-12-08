#pragma once
#include "editsequence.h"

namespace sceneforge::project {
struct SequenceMulticamRequest {
    QString operation, groupId, name, syncGroupId, audioId;
    QStringList cameraIds;
    QString cameraId;
    qint64 firstFrame = 0, endFrame = 0;
};
struct SequenceMulticamPlan {
    EditSequenceDraft sequence;
    QStringList notices;
    QString groupId;
};
// 使用用户已确认的同步基准；选段只覆盖独立输出轨，原机位及声音保持原状。
bool planSequenceMulticam(const EditSequenceDraft& sequence, const SequenceMulticamRequest& request,
    SequenceMulticamPlan* output, QString* error);
} // 命名空间 sceneforge::project
