#pragma once
#include "editsequencehistory.h"
#include <QSqlDatabase>

namespace sceneforge::project {
bool createSequenceHistoryTable(const QSqlDatabase& database, QString* error);
bool readSequenceHistory(const QSqlDatabase& database, const EditSequenceDraft& sequence, SequenceEditHistory* history, QString* error);
bool validateStoredSequenceHistories(const QSqlDatabase& database, const QList<EditSequenceDraft>& sequences, QString* error);
// 调用方必须把正式剪辑与历史保存放在同一事务；任一步失败都回滚。
bool saveSequenceHistories(const QSqlDatabase& database, const QList<EditSequenceDraft>& previous,
    const QList<EditSequenceDraft>& current, const SequenceHistoryMove* move, QString* error);
bool migrateSequenceHistories(const QSqlDatabase& database, QString* error);
bool resetSequenceHistoriesForPackage(const QSqlDatabase& database,
    const QList<EditSequenceDraft>& sequences, QString* error);
} // 命名空间 sceneforge::project
