#pragma once
#include "editsequence.h"
#include <QSet>

namespace sceneforge::project {
// 向选中轨道插入空白或删除区间并合拢；调用方在独立计划上执行并统一校验锁及整体结构。
void spliceSequenceRange(EditSequenceDraft* sequence, bool audioUnits, qint64 first, qint64 last, bool insert,
    const QStringList& scopeIds, const QSet<QString>& excludedIds, const QString& identitySeed, QStringList* notices);
}
