#include "editsequencestore.h"
#include "editsequencecodec.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
bool migrateSequenceSubtitleBindings(const QSqlDatabase& database, QString* error)
{
    QList<EditSequenceDraft> sequences;
    if (!loadEditSequences(database, &sequences, error)) return false;
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT data_json FROM edit_sequence_versions"))) {
        if (error) *error = query.lastError().text(); return false;
    }
    while (query.next()) {
        const auto data = QJsonDocument::fromJson(query.value(0).toString().toUtf8()).object();
        if (data.value("formatVersion") != QJsonValue(1) || data.contains("subtitleBindings")) {
            if (error) *error = QStringLiteral("旧版剪辑包含未来字幕关联字段，未执行迁移。"); return false;
        }
    }
    if (query.lastError().isValid()) { if (error) *error = query.lastError().text(); return false; }
    query.finish();
    // 外层迁移事务和已校验备份负责原子性，保留所有旧序列/版本/片段身份。
    return saveEditSequences(database, sequences, error);
}
} // 命名空间 sceneforge::project
