#pragma once
#include "editsequence.h"

namespace sceneforge::project {
struct SequenceMoveItem {
    QString id, parentId, label, kind, position;
    bool locked = false;
};
struct SequenceMoveChange {
    QString id, label, before, after;
    bool skipped = false;
};
struct SequenceMovePlan {
    EditSequenceDraft sequence;
    QList<SequenceMoveChange> changes;
    QStringList notices;
    qsizetype moved = 0, skipped = 0;
};
QList<SequenceMoveItem> sequenceMoveItems(const EditSequenceDraft& sequence);
// 选择会展开已开启联动的同步组；锁定或缺失组整组跳过，其他冲突整次拒绝。
bool planSequenceMove(const EditSequenceDraft& sequence, const QStringList& ids, qint64 deltaFrames,
    SequenceMovePlan* output, QString* error);
}
