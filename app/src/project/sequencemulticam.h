#pragma once
#include "editsequence.h"
#include "sequencesync.h"
#include <QMap>

namespace sceneforge::project {
struct SequenceMulticamState {
    bool ready = false;
    QString message;
    qint64 firstFrame = 0, endFrame = 0;
    QList<SequenceSyncState> sources, output;
};
bool validateSequenceMulticam(const EditSequenceDraft& sequence, QSet<QString>* identities, QString* error);
SequenceMulticamState sequenceMulticamState(const EditSequenceDraft& sequence, const SequenceMulticamGroup& group);
// 副本子集缺少完整机位／声音／输出／同步关系时，保留片段但移除多机位关联。
void pruneSequenceMulticam(EditSequenceDraft* sequence);
void clearSequenceMulticam(EditSequenceDraft* sequence);
void remapSequenceMulticam(EditSequenceDraft* sequence, const QMap<QString, QString>& ids);
} // 命名空间 sceneforge::project
