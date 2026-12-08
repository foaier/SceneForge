#pragma once
#include "editsequence.h"
#include <QStringList>

namespace sceneforge::project {
// 锁定属于剪辑实例；轨道锁包含其内容，片段锁同时保护所在轨道和显示层级。
bool validateSequenceLocks(const EditSequenceDraft& sequence, QString* error);
QStringList sequenceLockedChanges(const EditSequenceDraft& before, const EditSequenceDraft& after);
bool validateSequenceLockedEdit(const EditSequenceDraft& before, const EditSequenceDraft& after, QString* error);
// 仅用于构造独立副本的子集，正式编辑不能通过清理锁绕过保护。
void pruneSequenceLocks(EditSequenceDraft* sequence);
}
