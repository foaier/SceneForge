#pragma once
#include "editsequence.h"

namespace sceneforge::project {
struct SequenceCutRequest {
    QString operation, firstId, secondId;
    qint64 position = 0; // 视频／图形为序列帧；声音为序列 48 kHz 采样。
};
struct SequenceCutPlan {
    EditSequenceDraft sequence;
    QStringList notices;
};
// split 保留左段身份，新右段继承分组；append 保留独立片段；merge 仅消除可无损合并的切点。
bool planSequenceCut(const EditSequenceDraft& sequence, const SequenceCutRequest& request,
    SequenceCutPlan* output, QString* error);
}
