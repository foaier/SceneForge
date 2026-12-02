#pragma once

#include "documentimport.h"
#include <QList>
#include <QSqlDatabase>

namespace sceneforge::documents {

// 由作品仓库的现有事务统一提交，保证导入记录和剧本同时生效。
bool createImportTable(QSqlDatabase& database, QString* error);
bool loadImportRecords(const QSqlDatabase& database, QList<ImportRecord>* records, QString* error);
bool saveImportRecords(const QSqlDatabase& database, const QList<ImportRecord>& records, QString* error);

} // 命名空间 sceneforge::documents
