#pragma once
#include "editsequence.h"
#include <QSqlDatabase>

namespace sceneforge::project {
struct ProjectDraft;
bool validateProjectEditSequences(const ProjectDraft& project, QString* error);
bool createEditSequenceTable(const QSqlDatabase& database, QString* error);
bool migrateSequenceSubtitleBindings(const QSqlDatabase& database, QString* error);
bool loadEditSequences(const QSqlDatabase& database, QList<EditSequenceDraft>* sequences, QString* error);
// 由作品仓库的外层事务负责提交/回滚，与其他作品数据原子保存。
bool saveEditSequences(const QSqlDatabase& database, const QList<EditSequenceDraft>& sequences, QString* error);
bool sanitizeEditSequencesForPackage(const QSqlDatabase& database, bool story, bool storyboard,
                                    bool versions, QString* error);
}
