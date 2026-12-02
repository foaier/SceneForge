#include "documentimportstore.h"

#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QSqlQuery>
#include <QUuid>

namespace sceneforge::documents {
namespace {
bool valid(const ImportRecord& record)
{
    static const QRegularExpression hash(QStringLiteral("^[0-9a-f]{64}$"));
    return !QUuid::fromString(record.id).isNull() && !QUuid::fromString(record.episodeId).isNull()
        && !record.sourceName.isEmpty() && !record.createdAt.isEmpty() && hash.match(record.sha256).hasMatch()
        && (record.relativePath == QStringLiteral("media/originals/script-imports/%1/original.docx").arg(record.id)
            || record.relativePath == QStringLiteral("media/originals/script-imports/%1/original.pdf").arg(record.id)
            || record.relativePath == QStringLiteral("media/originals/script-imports/%1/original.fountain").arg(record.id)
            || record.relativePath == QStringLiteral("media/originals/script-imports/%1/original.fdx").arg(record.id))
        && record.reportJson.size() <= 32 * 1024 * 1024
        && QJsonDocument::fromJson(record.reportJson.toUtf8()).isObject();
}
}

bool createImportTable(QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    if (query.exec(QStringLiteral("CREATE TABLE document_imports (import_id TEXT PRIMARY KEY, "
        "episode_id TEXT NOT NULL, source_name TEXT NOT NULL, relative_path TEXT NOT NULL, "
        "sha256 TEXT NOT NULL, report_json TEXT NOT NULL, created_at TEXT NOT NULL)"))) return true;
    if (error) *error = QStringLiteral("无法创建文档导入记录表。");
    return false;
}

bool loadImportRecords(const QSqlDatabase& database, QList<ImportRecord>* records, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT import_id, episode_id, source_name, relative_path, "
        "sha256, report_json, created_at FROM document_imports ORDER BY created_at, import_id"))) {
        if (error) *error = QStringLiteral("无法读取文档导入记录。");
        return false;
    }
    QList<ImportRecord> loaded;
    while (query.next()) {
        ImportRecord record{query.value(0).toString(), query.value(1).toString(), query.value(2).toString(),
            query.value(3).toString(), query.value(4).toString(), query.value(5).toString(), query.value(6).toString()};
        if (!valid(record)) {
            if (error) *error = QStringLiteral("文档导入记录无效，作品原件已保留。");
            return false;
        }
        loaded.append(record);
    }
    *records = loaded;
    return true;
}

bool saveImportRecords(const QSqlDatabase& database, const QList<ImportRecord>& records, QString* error)
{
    QSet<QString> ids;
    for (const auto& record : records) {
        if (!valid(record) || ids.contains(record.id)) {
            if (error) *error = QStringLiteral("不能保存无效或重复的文档导入记录。");
            return false;
        }
        ids.insert(record.id);
    }
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("DELETE FROM document_imports"))) {
        if (error) *error = QStringLiteral("无法更新文档导入记录。");
        return false;
    }
    query.prepare(QStringLiteral("INSERT INTO document_imports VALUES(?, ?, ?, ?, ?, ?, ?)"));
    for (const auto& record : records) {
        query.bindValue(0, record.id);
        query.bindValue(1, record.episodeId);
        query.bindValue(2, record.sourceName);
        query.bindValue(3, record.relativePath);
        query.bindValue(4, record.sha256);
        query.bindValue(5, record.reportJson);
        query.bindValue(6, record.createdAt);
        if (!query.exec()) {
            if (error) *error = QStringLiteral("保存文档导入记录失败，剧本修改将回滚。");
            return false;
        }
    }
    return true;
}

} // 命名空间 sceneforge::documents
