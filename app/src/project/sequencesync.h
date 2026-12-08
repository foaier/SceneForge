#pragma once
#include "editsequence.h"
#include "sequencesynctime.h"
#include <QMap>
#include <QSet>

namespace sceneforge::project {
struct SequenceSyncState {
    QString contentId, status, message;
    SequenceSyncDelta drift;
};
bool validateSequenceSyncGroups(const EditSequenceDraft& sequence, QSet<QString>* identities, QString* error);
QList<SequenceSyncState> sequenceSyncStates(const EditSequenceDraft& sequence, const SequenceSyncGroup& group,
    const QString& referenceId = {});
void appendSequenceSyncNotices(const EditSequenceDraft& before, const EditSequenceDraft& after, QStringList* notices);
void inheritSequenceSyncMember(EditSequenceDraft* sequence, const QString& originalId, const QString& newId);
void mergeSequenceSyncMembers(EditSequenceDraft* sequence, const QString& retainedId, const QString& removedId);
// 分集复制时重映射后的来源身份可能改变，只更新原来仍有效的来源键，保留已有失效状态。
void remapSequenceSyncSources(const EditSequenceDraft& before, EditSequenceDraft* after, const QMap<QString, QString>& ids);
}
