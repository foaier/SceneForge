#include "trustpackage.h"
#include "trustcatalog.h"
#include "editsequencestore.h"
#include <QJsonDocument>
#include <QJsonArray>
#include <QJsonObject>
#include <QSaveFile>
#include <QSqlQuery>
#include <QSqlError>
#include <QDir>
#include <QUuid>

namespace sceneforge::project {
namespace {
bool fail(QString* error, const QString& message) { if (error) *error = message; return false; }
bool isRestricted(const ProjectPackageContents& c)
{ return c.usesMediaAllowlist() || !c.storyAndScript || !c.creativeBible || !c.storyboard || !c.visualReferences || !c.versions; }
QVariantMap retainedObjects(const QSqlDatabase& db, QString* error)
{
    QVariantMap objects;
    const auto tables = db.tables();
    const QList<QPair<QString, QString>> queries{
        {"project", "SELECT project_id,name FROM project_info"},
        {"episode", "SELECT episode_id,title FROM episodes"},
        {"text", "SELECT block_id,substr(content,1,80) FROM script_blocks"},
        {"script_version", "SELECT version_id,language FROM script_versions"},
        {"shot", "SELECT shot_id,title FROM shots"},
        {"media", "SELECT asset_id,source_name FROM media_assets"},
        {"document", "SELECT import_id,source_name FROM document_imports"},
        {"dialogue", "SELECT line_id,substr(json_extract(data_json,'$.text'),1,80) FROM dialogue_lines"},
        {"subtitle", "SELECT track_id,json_extract(data_json,'$.language') FROM subtitle_tracks"},
        {"voice_authorization", "SELECT authorization_id,json_extract(data_json,'$.terms.name') FROM voice_authorizations"}};
    for (const auto& [kind, sql] : queries) {
        // 历史资料包在恢复时迁移；这里仅读取其当时真实存在的资料表。
        const auto table = sql.section(" FROM ", 1, 1);
        if (!tables.contains(table)) continue;
        QSqlQuery q(db); if (!q.exec(sql)) { fail(error, q.lastError().text()); return {}; }
        while (q.next()) objects.insert(kind + ":" + q.value(0).toString(), QVariantMap{{"key", kind + ":" + q.value(0).toString()}, {"kind", kind}, {"title", q.value(1)}});
    }
    QSqlQuery media(db);
    if (tables.contains("media_assets") && !media.exec("SELECT asset_id,relative_path,sha256,media_type,source_type,created_at FROM media_assets")) { fail(error, media.lastError().text()); return {}; }
    while (media.next()) {
        const auto key = "media:" + media.value(0).toString(); auto object = objects.value(key).toMap();
        object.insert("systemObserved", QVariantMap{{"path", media.value(1)}, {"sha256", media.value(2)},
            {"mediaType", media.value(3)}, {"sourceType", media.value(4)}, {"createdAt", media.value(5)}});
        objects.insert(key, object);
    }
    QSqlQuery images(db);
    if (tables.contains("visual_references") && !images.exec("SELECT assets_json FROM visual_references")) { fail(error, images.lastError().text()); return {}; }
    while (images.next()) for (const auto& value : QJsonDocument::fromJson(images.value(0).toByteArray()).array()) {
        auto asset = value.toObject().toVariantMap(); const auto key = "image:" + asset.value("id").toString();
        asset.insert("key", key); asset.insert("kind", "image"); objects.insert(key, asset);
    }
    QList<EditSequenceDraft> sequences;
    if (tables.contains("edit_sequence_versions") && !loadEditSequences(db, &sequences, error)) return {};
    ProjectDraft draft; draft.editSequences = sequences; const auto fonts = trustAssetCatalog({}, draft);
    for (auto it = fonts.begin(); it != fonts.end(); ++it)
        if (it.key().startsWith("font:") || it.key().startsWith("sequence:")) objects.insert(it.key(), it.value());
    return objects;
}
}
bool captureTrustPackageRecords(const QSqlDatabase& db, QVariantList* records, QString* error)
{
    QSqlQuery q(db);
    if (!q.exec("SELECT revision_id,scope_type,scope_id,created_at,summary,snapshot_json FROM content_history WHERE rowid IN "
        "(SELECT MAX(rowid) FROM content_history WHERE scope_type IN ('trust_rights','trust_generation','trust_credential') GROUP BY scope_type,scope_id)")) return fail(error, q.lastError().text());
    while (q.next()) {
        const auto document = QJsonDocument::fromJson(q.value(5).toByteArray());
        if (!document.isObject()) return fail(error, QStringLiteral("来源记录损坏，不能生成资料包。"));
        records->append(QVariantMap{{"id", q.value(0)}, {"scope", q.value(1)}, {"key", q.value(2)},
            {"time", q.value(3)}, {"summary", q.value(4)}, {"data", document.object().toVariantMap()}});
    }
    return !q.lastError().isValid() || fail(error, q.lastError().text());
}
bool restoreFilteredTrustRecords(const QSqlDatabase& db, const ProjectPackageContents& contents, const QVariantList& records, QString* error)
{
    if (!isRestricted(contents)) return true;
    auto objects = retainedObjects(db, error); if (error && !error->isEmpty()) return false;
    for (auto it = objects.begin(); it != objects.end();) {
        const auto kind = it.value().toMap().value("kind").toString();
        if ((!contents.storyAndScript && QStringList{"text", "script_version", "document", "dialogue", "subtitle"}.contains(kind))
            || (!contents.storyboard && (kind == "shot" || kind == "sequence"))
            || (!contents.visualReferences && kind == "image")) it = objects.erase(it);
        else ++it;
    }
    QSqlQuery remove(db);
    if (!remove.exec("DELETE FROM content_history WHERE scope_type LIKE 'trust_%'")) return fail(error, remove.lastError().text());
    for (const auto& value : records) {
        const auto row = value.toMap(); const auto key = row.value("key").toString();
        // 范围包不带作品/剧集的混合正文或凭证原始声明，只保留所选对象当前授权与最小生成事实。
        if (!objects.contains(key) || key.startsWith("project:") || key.startsWith("episode:") || row.value("scope") == "trust_credential") continue;
        auto data = row.value("data").toMap(); QStringList sources;
        for (const auto& source : data.value("sourceKeys").toStringList()) if (objects.contains(source)) sources.append(source);
        data.insert("sourceKeys", sources);
        if (row.value("scope") == "trust_generation") data.remove("sourceManifest");
        if (!contents.notes && row.value("scope") == "trust_rights") data.insert("notes", "");
        QSqlQuery insert(db);
        insert.prepare("INSERT INTO content_history(revision_id,scope_type,scope_id,created_at,summary,snapshot_json) VALUES(?,?,?,?,?,?)");
        for (const auto& field : {"id", "scope", "key", "time", "summary"}) insert.addBindValue(row.value(field));
        insert.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact)));
        if (!insert.exec()) return fail(error, insert.lastError().text());
    }
    return true;
}

bool writeTrustPackageReports(const QString& databasePath, const QString& outputRoot, const ProjectPackageContents& contents, QStringList* files, QString* error)
{
    const auto connection = "trust-package-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    bool success = false;
    {
        auto db = QSqlDatabase::addDatabase("QSQLITE", connection); db.setDatabaseName(databasePath); db.setConnectOptions("QSQLITE_OPEN_READONLY");
        if (!db.open()) fail(error, db.lastError().text());
        else {
            const auto objects = retainedObjects(db, error); QVariantList records;
            if ((!error || error->isEmpty()) && captureTrustPackageRecords(db, &records, error)) {
                QVariantList sources, rights, checks;
                QMap<QString, QVariantMap> declarations, generation, credentials;
                for (const auto& value : records) {
                    const auto row = value.toMap();
                    if (row.value("scope") == "trust_rights") declarations.insert(row.value("key").toString(), row.value("data").toMap());
                    if (row.value("scope") == "trust_generation") generation.insert(row.value("key").toString(), row.value("data").toMap());
                    if (row.value("scope") == "trust_credential") credentials.insert(row.value("key").toString(), row.value("data").toMap());
                }
                for (auto it = objects.begin(); it != objects.end(); ++it) {
                    auto knownSources = declarations.value(it.key()).value("sourceKeys").toStringList();
                    for (const auto& source : generation.value(it.key()).value("sourceKeys").toStringList())
                        if (objects.contains(source) && !knownSources.contains(source)) knownSources.append(source);
                    sources.append(QVariantMap{{"object", it.value()}, {"systemObservedGeneration", generation.value(it.key())},
                        {"contentCredential", credentials.value(it.key())},
                        {"userDeclaredOrigin", declarations.value(it.key()).value("origin", "unknown")},
                        {"knownSourceKeys", knownSources}});
                    rights.append(QVariantMap{{"object", it.value()}, {"userDeclaration", declarations.value(it.key(), defaultTrustRights())},
                        {"systemVerifiedRights", false}, {"notice", QStringLiteral("用户填写的授权与证明说明未经系统验证；未知不等于可商用。")}});
                }
                QSqlQuery reports(db);
                success = reports.exec("SELECT scope_type,scope_id,created_at,snapshot_json FROM content_history WHERE scope_type IN ('trust_risk_review','delivery_review','trust_ack') ORDER BY rowid");
                if (!success) fail(error, reports.lastError().text());
                while (success && reports.next()) checks.append(QVariantMap{{"scope", reports.value(0)}, {"key", reports.value(1)},
                    {"time", reports.value(2)}, {"historicalReport", QJsonDocument::fromJson(reports.value(3).toByteArray()).toVariant()}, {"current", false}});
                const auto write = [&](const QString& name, const QVariantList& rows) {
                    if (!success) return;
                    const QString relative = "trust-reports/" + name + ".json";
                    if (!QDir(outputRoot).mkpath("trust-reports")) { success = fail(error, QStringLiteral("无法创建资料报告目录。")); return; }
                    QSaveFile file(QDir(outputRoot).filePath(relative));
                    const auto bytes = QJsonDocument::fromVariant(QVariantMap{{"format", "sceneforge.trust-report.v1"}, {"rows", rows},
                        {"restrictedScope", isRestricted(contents)}, {"needsReviewAfterRestore", true},
                        {"notice", QStringLiteral("仅覆盖资料包选择范围；恢复或交付前须重新检查。记录事实、用户声明及未知分别呈现，不能替代用户、平台或专业人员的最终判断。")}}).toJson(QJsonDocument::Indented);
                    if (!file.open(QIODevice::WriteOnly) || file.write(bytes) != bytes.size() || !file.commit()) success = fail(error, QStringLiteral("资料报告写入失败。"));
                    else files->append(relative);
                };
                if (contents.sourceReport) write("sources", sources);
                if (contents.rightsReport) write("rights", rights);
                if (contents.checkReport) write("checks", checks);
            }
            db.close();
        }
    }
    QSqlDatabase::removeDatabase(connection); return success;
}
}
