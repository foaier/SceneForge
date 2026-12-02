#pragma once

#include <QSqlDatabase>
#include <QStringList>

namespace sceneforge::project {

// 建表、迁移和写入由仓库的外层事务统一保护。
bool createSceneReferenceTable(QSqlDatabase& database, QString* error);
bool migrateSceneReferenceSchema(QSqlDatabase& database, QString* error);
bool loadSceneReferences(const QSqlDatabase& database, const QString& sceneId, QStringList* ids, QString* error);
bool saveSceneReferences(const QSqlDatabase& database, const QString& sceneId, const QStringList& ids, QString* error);

} // 命名空间 sceneforge::project
