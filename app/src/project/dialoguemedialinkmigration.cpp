#include "dialoguelinestore.h"
#include "projectdraft.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
bool migrateDialogueMediaLinks(const QSqlDatabase& database, QString* error)
{
    const auto fail = [&] { if (error) *error = QStringLiteral("旧版对白媒体关联迁移失败，记录损坏、含未知关联字段或无法写入；原记录已保留。"); return false; };
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT line_id,episode_id,data_json FROM dialogue_lines"))) return fail();
    QList<QPair<QString, QString>> updates;
    ProjectDraft draft;
    while (query.next()) {
        const auto document = QJsonDocument::fromJson(query.value(2).toString().toUtf8());
        auto row = document.object();
        if (!document.isObject() || !row.value("audioCandidates").isArray()) return fail();
        QJsonArray candidates;
        for (const auto& value : row.value("audioCandidates").toArray()) {
            auto audio = value.toObject();
            if (!value.isObject() || audio.contains("mediaLink")) return fail();
            audio.insert("mediaLink", QJsonObject{}); candidates.append(audio);
        }
        row.insert("audioCandidates", candidates);
        DialogueLineDraft line;
        if (!decodeDialogueLine(row.toVariantMap(), &line, error) || line.id != query.value(0).toString()
            || line.episodeId != query.value(1).toString()) return fail();
        updates.append({line.id, QString::fromUtf8(QJsonDocument(row).toJson(QJsonDocument::Compact))}); draft.dialogueLines.append(line);
    }
    if (query.lastError().isValid()) return fail();
    query.finish();
    if (!query.exec(QStringLiteral("SELECT asset_id,media_type,format,file_size FROM media_assets"))) return fail();
    while (query.next()) {
        MediaAssetDraft asset;
        asset.id = query.value(0).toString(); asset.mediaType = query.value(1).toString();
        asset.format = query.value(2).toString(); asset.fileSize = query.value(3).toLongLong(); draft.mediaAssets.append(asset);
    }
    if (query.lastError().isValid()) return fail();
    query.finish();
    if (!validateDialogueAudio(draft, error)) return false;
    for (const auto& update : updates) {
        query.prepare(QStringLiteral("UPDATE dialogue_lines SET data_json=? WHERE line_id=?"));
        query.addBindValue(update.second); query.addBindValue(update.first);
        if (!query.exec()) return fail();
    }
    return true;
}
} // 命名空间 sceneforge::project
