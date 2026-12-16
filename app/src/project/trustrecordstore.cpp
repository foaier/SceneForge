#include "projectrepository.h"
#include "trustrecordstore.h"
#include "trustcatalog.h"
#include <QDateTime>
#include <QJsonDocument>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace sceneforge::project {
namespace {
bool validScope(const QString& scope)
{
    return QStringList{"trust_rights", "trust_ack", "trust_risk_rules", "trust_risk_review", "trust_label_rules", "trust_credential", "trust_generation", "trust_change"}.contains(scope);
}
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
QVariantMap row(const QSqlQuery& query)
{
    auto data = QJsonDocument::fromJson(query.value(4).toByteArray()).toVariant().toMap();
    if (query.value(1) == "trust_rights" && data.contains("sourceKeys"))
        data.insert("sourceKeys", data.value("sourceKeys").toStringList());
    return {{"recordId", query.value(0)}, {"scope", query.value(1)}, {"key", query.value(2)},
        {"recordedAt", query.value(3)}, {"data", data}};
}
}
QVariantMap ProjectRepository::trustCatalog(const ProjectDraft& draft, QString* error) const
{
    const auto provenance = trustRecords("trust_generation", error);
    if (error && !error->isEmpty()) return {};
    return trustAssetCatalog(m_currentProject, draft, provenance);
}
QVariantMap ProjectRepository::trustRecords(const QString& scope, QString* error) const
{
    if (error) error->clear();
    if (!hasOpenProject() || !validScope(scope)) { fail(error, QStringLiteral("来源记录范围无效或作品已关闭。")); return {}; }
    QSqlQuery query(m_database);
    query.prepare("SELECT revision_id,scope_type,scope_id,created_at,snapshot_json FROM content_history WHERE rowid IN "
        "(SELECT MAX(rowid) FROM content_history WHERE scope_type=? GROUP BY scope_id) ORDER BY rowid");
    query.addBindValue(scope);
    if (!query.exec()) { fail(error, query.lastError().text()); return {}; }
    QVariantMap result;
    while (query.next()) {
        if (!QJsonDocument::fromJson(query.value(4).toByteArray()).isObject() || result.size() >= 20000) {
            fail(error, QStringLiteral("来源记录损坏或超出当前 20000 项容量；不能当作没有风险。")); return {};
        }
        const auto entry = row(query);
        if (scope == "trust_rights") {
            // 使用独立的格式检查目录，历史中的已删除来源仍可展示，不能把坏字段当成已确认。
            const auto data = QJsonDocument::fromJson(query.value(4).toByteArray()).toVariant().toMap();
            const auto key = query.value(2).toString();
            QVariantMap formatCatalog{{key, QVariantMap{}}};
            for (const auto& source : data.value("sourceKeys").toStringList()) formatCatalog.insert(source, QVariantMap{});
            QString validation;
            if (!validateTrustRights(data, key, formatCatalog, {}, &validation)) {
                fail(error, QStringLiteral("权利记录损坏：") + validation); return {};
            }
        }
        result.insert(query.value(2).toString(), entry);
    }
    if (query.lastError().isValid()) { fail(error, query.lastError().text()); return {}; }
    return result;
}
QVariantList ProjectRepository::trustRecordHistory(const QString& key, int offset, QString* error) const
{
    if (error) error->clear();
    if (!hasOpenProject() || offset < 0) { fail(error, QStringLiteral("作品已关闭或历史位置无效。")); return {}; }
    QSqlQuery query(m_database);
    query.prepare("SELECT revision_id,scope_type,scope_id,created_at,snapshot_json FROM content_history "
        "WHERE scope_type IN ('trust_rights','trust_ack','trust_risk_rules','trust_risk_review','trust_label_rules','trust_credential','trust_generation','trust_change') "
        "AND (?='' OR scope_id=?) ORDER BY rowid DESC LIMIT 101 OFFSET ?");
    query.addBindValue(key.isNull() ? QStringLiteral("") : key); query.addBindValue(key.isNull() ? QStringLiteral("") : key); query.addBindValue(offset);
    if (!query.exec()) { fail(error, query.lastError().text()); return {}; }
    QVariantList result;
    while (query.next()) {
        if (!QJsonDocument::fromJson(query.value(4).toByteArray()).isObject()) { fail(error, QStringLiteral("来源历史记录损坏。")); return {}; }
        result.append(row(query));
    }
    if (query.lastError().isValid()) { fail(error, query.lastError().text()); return {}; }
    return result;
}
bool ProjectRepository::appendTrustRecord(const QString& scope, const QString& key, const QVariantMap& data,
    const QString& expectedRecordId, QString* error)
{
    if (error) error->clear();
    const auto bytes = QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact);
    if (!hasOpenProject() || !validScope(scope) || key.isEmpty() || key.size() > 200 || bytes.size() > 1024 * 1024)
        return fail(error, QStringLiteral("来源记录的身份、范围或大小无效。"));
    if (!m_database.transaction()) return fail(error, m_database.lastError().text());
    QSqlQuery current(m_database);
    current.prepare("SELECT revision_id FROM content_history WHERE scope_type=? AND scope_id=? ORDER BY rowid DESC LIMIT 1");
    current.addBindValue(scope); current.addBindValue(key);
    if (!current.exec()) { m_database.rollback(); return fail(error, current.lastError().text()); }
    const auto previous = current.next() ? current.value(0).toString() : QString{}; current.finish();
    if (previous != expectedRecordId) { m_database.rollback(); return fail(error, QStringLiteral("来源记录已变化，请重新核对后保存。")); }
    QSqlQuery query(m_database);
    query.prepare("INSERT INTO content_history(revision_id,scope_type,scope_id,created_at,summary,snapshot_json) VALUES(?,?,?,?,?,?)");
    query.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces)); query.addBindValue(scope); query.addBindValue(key);
    query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)); query.addBindValue(QStringLiteral("来源、授权或复核记录"));
    query.addBindValue(QString::fromUtf8(bytes));
    if (!query.exec() || !m_database.commit()) { m_database.rollback(); return fail(error, QStringLiteral("来源记录保存失败，原记录保持不变。")); }
    return true;
}

bool rebindTrustProject(const QSqlDatabase& database, const QString& oldId, const QString& newId, QString* error)
{
    const auto oldKey = "project:" + oldId, newKey = "project:" + newId;
    QSqlQuery read(database);
    if (!read.exec("SELECT revision_id,scope_id,snapshot_json FROM content_history WHERE scope_type IN ('trust_rights','trust_generation')"))
        return fail(error, read.lastError().text());
    QVariantList updates;
    while (read.next()) {
        const auto json = QJsonDocument::fromJson(read.value(2).toByteArray());
        if (!json.isObject()) return fail(error, QStringLiteral("恢复时发现损坏的权利记录。"));
        auto data = json.toVariant().toMap(); auto sources = data.value("sourceKeys").toStringList();
        const bool remapSources = sources.contains(oldKey), remapKey = read.value(1) == oldKey;
        if (!remapSources && !remapKey) continue;
        for (auto& source : sources) if (source == oldKey) source = newKey;
        data.insert("sourceKeys", sources);
        updates.append(QVariantMap{{"id", read.value(0)}, {"key", remapKey ? newKey : read.value(1).toString()}, {"data", data}});
    }
    if (read.lastError().isValid()) return fail(error, read.lastError().text());
    read.finish();
    for (const auto& value : updates) {
        const auto update = value.toMap(); QSqlQuery write(database);
        write.prepare("UPDATE content_history SET scope_id=?,snapshot_json=? WHERE revision_id=?");
        write.addBindValue(update.value("key"));
        write.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(update.value("data")).toJson(QJsonDocument::Compact)));
        write.addBindValue(update.value("id"));
        if (!write.exec()) return fail(error, write.lastError().text());
    }
    // 历史确认保留供审计；新作品身份进入复核依据，不自动沿用原作品确认。
    QSqlQuery history(database);
    history.prepare("UPDATE content_history SET scope_id=? WHERE scope_type LIKE 'trust_%' AND scope_id=?");
    history.addBindValue(newKey); history.addBindValue(oldKey);
    return history.exec() || fail(error, history.lastError().text());
}
}
