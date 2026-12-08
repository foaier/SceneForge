#pragma once
#include "editsequence.h"

namespace sceneforge::project {
struct SequenceFineEditRequest {
    QString operation, clipId, edge;
    qint64 delta = 0; // 画面／图形为当前序列帧；声音为 48 kHz 采样。
    QStringList rippleIds;
};
struct SequenceFineEditPlan {
    EditSequenceDraft sequence;
    QStringList notices;
};
bool planSequenceFineEdit(const EditSequenceDraft& sequence, const SequenceFineEditRequest& request,
    SequenceFineEditPlan* result, QString* error);
}
