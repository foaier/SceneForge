#pragma once
#include "editsequence.h"
#include <QSet>

namespace sceneforge::project {
QSet<QString> sequenceContentIds(const EditSequenceDraft& sequence);
bool validateSequenceGroups(const EditSequenceDraft& sequence, QSet<QString>* identities, QString* error);
// 删除片段或轨道时只清理成员引用，保留空分组供补片和撤销。
void pruneSequenceGroups(EditSequenceDraft* sequence);
QString sequenceGroupKindName(const QString& kind);
// 在独立新轨道上放入所选成员，保留相对位置和原生入出点；失败不改变接收对象。
bool reuseSequenceGroup(const EditSequenceDraft& source, const QString& groupId, const EditSequenceDraft& target,
    qint64 firstFrame, EditSequenceDraft* output, QStringList* notices, QString* error);
} // 命名空间 sceneforge::project
