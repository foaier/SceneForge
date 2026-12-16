#include "trustprovenance.h"
#include "trustcatalog.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlQuery>
#include <QSqlError>
#include <QUuid>
#include <QDir>
#include <QFile>
#include <algorithm>

namespace sceneforge::project {
bool recordTrustGeneration(const QSqlDatabase& db, const ProjectInfo& info, const ProjectDraft& before,
                           const ProjectDraft& after, QString* error)
{
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    const auto catalog = trustAssetCatalog(info, after), oldCatalog = trustAssetCatalog(info, before);
    for (auto it = catalog.begin(); it != catalog.end(); ++it) {
        if (oldCatalog.contains(it.key())) continue;
        const auto observed = it.value().toMap().value("observed").toMap();
        const auto relative = observed.value("path").toString(); if (relative.isEmpty()) continue;
        QFile sidecar(QDir(info.path).filePath(relative + ".source.json")); if (!sidecar.exists()) continue;
        if (!sidecar.open(QIODevice::ReadOnly) || sidecar.size() > 65536) return fail(QStringLiteral("衍生来源记录无法读取。"));
        const auto metadata = QJsonDocument::fromJson(sidecar.readAll()).object();
        if (metadata.value("outputSha256").toString() != observed.value("sha256").toString()) return fail(QStringLiteral("衍生来源与输出摘要不匹配。"));
        QStringList sourceKeys;
        for (const auto& source : metadata.value("sources").toArray()) for (const auto& kind : {"media", "image"}) {
            const auto key = QString(kind) + ":" + source.toObject().value("id").toString();
            if (key != it.key() && catalog.contains(key) && !sourceKeys.contains(key)
                && catalog.value(key).toMap().value("observed").toMap().value("sha256").toString() == source.toObject().value("sha256").toString()) sourceKeys.append(key);
        }
        const QVariantMap data{{"operation", "local_media_derivation"}, {"origin", "unknown"}, {"sourceKeys", sourceKeys},
            {"contentDigest", trustContentDigest(it.value().toMap())}, {"sourceManifest", metadata.toVariantMap()},
            {"notice", QStringLiteral("从未签名旁车关联摘要匹配的本地来源；不证明作者身份或授权。未在作品中找到的源身份仍在旁车记录中。")}};
        QSqlQuery insert(db);
        insert.prepare("INSERT INTO content_history(revision_id,scope_type,scope_id,created_at,summary,snapshot_json) VALUES(?,'trust_generation',?,?,?,?)");
        insert.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces)); insert.addBindValue(it.key());
        insert.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)); insert.addBindValue(QStringLiteral("导入衍生来源关联"));
        insert.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact)));
        if (!insert.exec()) return fail(insert.lastError().text());
    }
    auto tasks = after.aiGenerationTasks;
    // 显式清理发送记录之前保留最小生成事实，不保留请求正文、指令或未采用候选。
    for (const auto& task : before.aiGenerationTasks)
        if (std::none_of(tasks.cbegin(), tasks.cend(), [&](const auto& t) { return t.id == task.id; })) tasks.append(task);
    std::sort(tasks.begin(), tasks.end(), [](const auto& a, const auto& b) { return a.createdAt < b.createdAt; });
    for (const auto& task : tasks) {
        const auto manifest = QJsonDocument::fromJson(task.contextManifestJson.toUtf8()).object();
        QStringList keys, sourceKeys;
        for (const auto& episode : after.episodes) for (const auto& reference : episode.visualReferences) for (const auto& image : reference.assets)
            if (image.toMap().value("generationTaskId") == task.id) keys.append("image:" + image.toMap().value("id").toString());
        if (task.operation == "video_generate") for (const auto& value : QJsonDocument::fromJson(task.candidateText.toUtf8()).array()) {
            const auto key = "media:" + value.toObject().value("mediaAssetId").toString();
            if (catalog.contains(key)) keys.append(key);
        }
        for (const auto& value : manifest.value("savedCandidateVersions").toArray()) {
            const auto key = "script_version:" + value.toObject().value("versionId").toString();
            if (catalog.contains(key)) keys.append(key);
        }
        const auto previous = std::find_if(before.aiGenerationTasks.cbegin(), before.aiGenerationTasks.cend(), [&](const auto& t) { return t.id == task.id; });
        if (task.status == "accepted" && (previous == before.aiGenerationTasks.cend() || previous->status != "accepted")) {
            for (auto it = catalog.begin(); it != catalog.end(); ++it) {
                const auto kind = it.value().toMap().value("kind").toString();
                if (!QStringList{"text", "script_version", "project", "episode", "shot"}.contains(kind)) continue;
                if (it.value().toMap().value("observed") != oldCatalog.value(it.key()).toMap().value("observed")) keys.append(it.key());
            }
        }
        auto sources = manifest.value("sources").toArray();
        for (const auto& value : manifest.value("sourceManifest").toArray()) sources.append(value);
        for (const auto& value : manifest.value("referenceAssetIds").toArray()) sources.append(QJsonObject{{"id", value}});
        for (const auto& value : sources) {
            const auto sourceId = value.toObject().value("id").toString();
            for (const auto& kind : {"text", "image", "media", "script_version", "document"}) {
                const auto key = QString(kind) + ":" + sourceId;
                if (catalog.contains(key) && !keys.contains(key) && !sourceKeys.contains(key)) sourceKeys.append(key);
            }
        }
        keys.removeDuplicates();
        for (const auto& key : keys) {
            QSqlQuery current(db);
            current.prepare("SELECT snapshot_json FROM content_history WHERE scope_type='trust_generation' AND scope_id=? ORDER BY rowid DESC LIMIT 1");
            current.addBindValue(key); if (!current.exec()) return fail(current.lastError().text());
            if (current.next()) {
                const auto previousData = QJsonDocument::fromJson(current.value(0).toByteArray()).object();
                if (previousData.value("taskId") == task.id || previousData.value("taskCreatedAt").toString() > task.createdAt) continue;
            }
            current.finish();
            const auto origin = task.operation.contains("rewrite") || task.operation.contains("translate") ? "ai_assisted" : "ai_generated";
            const QVariantMap data{{"taskId", task.id}, {"taskCreatedAt", task.createdAt}, {"service", task.serviceName},
                {"model", task.model}, {"generatedAt", manifest.value("generationCompletedAt").toString()}, {"recordedTaskUpdateAt", task.updatedAt}, {"operation", task.operation}, {"origin", origin},
                {"sourceKeys", sourceKeys}, {"serviceRights", manifest.value("serviceDisclosure").toObject().value("rights").toString()},
                {"contentDigest", trustContentDigest(catalog.value(key).toMap())}};
            QSqlQuery insert(db);
            insert.prepare("INSERT INTO content_history(revision_id,scope_type,scope_id,created_at,summary,snapshot_json) VALUES(?,'trust_generation',?,?,?,?)");
            insert.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces)); insert.addBindValue(key);
            insert.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
            insert.addBindValue(QStringLiteral("系统记录生成来源；不含请求正文"));
            insert.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact)));
            if (!insert.exec()) return fail(insert.lastError().text());
        }
    }
    for (auto it = catalog.begin(); it != catalog.end(); ++it) {
        if (!oldCatalog.contains(it.key())) continue;
        const auto old = oldCatalog.value(it.key()).toMap(); const auto now = it.value().toMap();
        if (old.value("observed") == now.value("observed") && old.value("sourceKeys") == now.value("sourceKeys")) continue;
        QStringList changedFields; const auto oldData = old.value("observed").toMap(), nowData = now.value("observed").toMap();
        for (auto field = nowData.begin(); field != nowData.end(); ++field) if (field.value() != oldData.value(field.key())) changedFields.append(field.key());
        if (old.value("sourceKeys") != now.value("sourceKeys")) changedFields.append("sourceKeys");
        const QVariantMap data{{"event", "content_or_source_changed"}, {"kind", now.value("kind")}, {"objectId", now.value("objectId")},
            {"changedFields", changedFields}, {"previousDigest", trustDigest(old)}, {"currentDigest", trustDigest(now)},
            {"notice", QStringLiteral("本机内容/关联修改记录；不判断修改是否由人工或模型完成。")}};
        QSqlQuery insert(db);
        insert.prepare("INSERT INTO content_history(revision_id,scope_type,scope_id,created_at,summary,snapshot_json) VALUES(?,'trust_change',?,?,?,?)");
        insert.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces)); insert.addBindValue(it.key());
        insert.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
        insert.addBindValue(QStringLiteral("内容/来源关联已修改")); insert.addBindValue(QString::fromUtf8(QJsonDocument::fromVariant(data).toJson(QJsonDocument::Compact)));
        if (!insert.exec()) return fail(insert.lastError().text());
    }
    return true;
}
}
