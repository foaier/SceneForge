#include "voiceauthorizationstore.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>
namespace sceneforge::project {
namespace { bool failure(const QSqlQuery& q, QString* error) { if (error) *error = QStringLiteral("声音授权存取失败：") + q.lastError().text(); return false; } }
bool createVoiceAuthorizationTable(const QSqlDatabase& db, QString* error)
{
    QSqlQuery q(db);
    return q.exec("CREATE TABLE voice_authorizations (authorization_id TEXT PRIMARY KEY, data_json TEXT NOT NULL)") || failure(q, error);
}
bool loadVoiceAuthorizations(const QSqlDatabase& db, QList<VoiceAuthorizationDraft>* records, QString* error)
{
    QSqlQuery q(db); if (!q.exec("SELECT authorization_id,data_json FROM voice_authorizations ORDER BY rowid")) return failure(q, error);
    QList<VoiceAuthorizationDraft> loaded;
    while (q.next()) {
        const auto json = QJsonDocument::fromJson(q.value(1).toString().toUtf8()); VoiceAuthorizationDraft record;
        if (!json.isObject() || !decodeVoiceAuthorization(json.object().toVariantMap(), &record, error) || record.id != q.value(0)) {
            if (error && error->isEmpty()) *error = QStringLiteral("声音授权记录损坏，原库已保留。"); return false;
        }
        loaded.append(std::move(record));
    }
    if (q.lastError().isValid()) return failure(q, error);
    *records = std::move(loaded); return true;
}
bool saveVoiceAuthorizations(const QSqlDatabase& db, const QList<VoiceAuthorizationDraft>& records, QString* error)
{
    QSqlQuery q(db); if (!q.exec("DELETE FROM voice_authorizations")) return failure(q, error);
    for (const auto& record : records) {
        q.prepare("INSERT INTO voice_authorizations(authorization_id,data_json) VALUES(?,?)"); q.addBindValue(record.id);
        q.addBindValue(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(voiceAuthorizationMap(record))).toJson(QJsonDocument::Compact)));
        if (!q.exec()) return failure(q, error);
    }
    return true;
}
}
