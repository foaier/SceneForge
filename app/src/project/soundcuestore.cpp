#include "soundcuestore.h"
#include "dialogueline.h"
#include "projectdraft.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
bool failed(const QSqlQuery& query, QString* error)
{
    if (error) *error = QStringLiteral("声音条目存取失败：") + query.lastError().text();
    return false;
}
QString jsonText(const QJsonObject& value)
{ return QString::fromUtf8(QJsonDocument(value).toJson(QJsonDocument::Compact)); }
}
bool createSoundCueTable(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    return query.exec(QStringLiteral("CREATE TABLE sound_cues(cue_id TEXT PRIMARY KEY, "
        "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, data_json TEXT NOT NULL)")) || failed(query, error);
}
bool loadSoundCues(const QSqlDatabase& database, QList<SoundCueDraft>* cues, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT cue_id,episode_id,data_json FROM sound_cues ORDER BY rowid"))) return failed(query, error);
    QList<SoundCueDraft> loaded;
    while (query.next()) {
        const auto json = QJsonDocument::fromJson(query.value(2).toString().toUtf8());
        SoundCueDraft cue;
        if (!json.isObject() || !decodeSoundCue(json.object().toVariantMap(), &cue, error)
            || cue.id != query.value(0).toString() || cue.episodeId != query.value(1).toString()) {
            if (error) *error = QStringLiteral("声音条目损坏或身份不一致，原数据库已保留。");
            return false;
        }
        loaded.append(cue);
    }
    if (query.lastError().isValid()) return failed(query, error);
    *cues = std::move(loaded); return true;
}
bool saveSoundCues(const QSqlDatabase& database, const QList<SoundCueDraft>& cues, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("DELETE FROM sound_cues"))) return failed(query, error);
    for (const auto& cue : cues) {
        query.prepare(QStringLiteral("INSERT INTO sound_cues(cue_id,episode_id,data_json) VALUES(?,?,?)"));
        query.addBindValue(cue.id); query.addBindValue(cue.episodeId);
        query.addBindValue(jsonText(QJsonObject::fromVariantMap(soundCueMap(cue))));
        if (!query.exec()) return failed(query, error);
    }
    return true;
}
bool migrateAudioPositions(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT line_id,episode_id,data_json FROM dialogue_lines"))) return failed(query, error);
    QList<QPair<QString, QString>> updates;
    ProjectDraft audioDraft;
    while (query.next()) {
        const auto json = QJsonDocument::fromJson(query.value(2).toString().toUtf8());
        auto row = json.object();
        bool valid = json.isObject() && row.value("audioCandidates").isArray();
        QJsonArray candidates;
        for (const auto& entry : row.value("audioCandidates").toArray()) {
            auto audio = entry.toObject();
            valid = valid && entry.isObject() && !audio.contains("positionUnresolved");
            audio.insert("positionUnresolved", false); candidates.append(audio);
        }
        row.insert("audioCandidates", candidates);
        // v26→v27 只迁移位置。当前解码器验证时临时补齐后续版本字段，不提前写入 v29 字段。
        auto validationRow = row;
        QJsonArray validationCandidates;
        for (const auto& value : candidates) {
            auto audio = value.toObject(); valid = valid && !audio.contains("mediaLink");
            audio.insert("mediaLink", QJsonObject{}); validationCandidates.append(audio);
        }
        validationRow.insert("audioCandidates", validationCandidates);
        DialogueLineDraft line;
        if (!valid || !decodeDialogueLine(validationRow.toVariantMap(), &line, error)
            || line.id != query.value(0).toString() || line.episodeId != query.value(1).toString()) {
            if (error) *error = QStringLiteral("旧版录音结构损坏或含未知位置字段，原数据已保留。");
            return false;
        }
        updates.append({line.id, jsonText(row)});
        audioDraft.dialogueLines.append(line);
    }
    if (query.lastError().isValid()) return failed(query, error);
    query.finish();
    // 解码只能确认结构；迁移提交前还要校验片段、授权与素材，避免升级后才发现旧候选不可读。
    if (!query.exec(QStringLiteral("SELECT asset_id,media_type,format,file_size FROM media_assets"))) return failed(query, error);
    while (query.next()) {
        MediaAssetDraft asset;
        asset.id = query.value(0).toString(); asset.mediaType = query.value(1).toString();
        asset.format = query.value(2).toString(); asset.fileSize = query.value(3).toLongLong();
        audioDraft.mediaAssets.append(asset);
    }
    if (query.lastError().isValid()) return failed(query, error);
    query.finish();
    if (!validateDialogueAudio(audioDraft, error)) return false;
    for (const auto& update : updates) {
        query.prepare(QStringLiteral("UPDATE dialogue_lines SET data_json=? WHERE line_id=?"));
        query.addBindValue(update.second); query.addBindValue(update.first);
        if (!query.exec()) return failed(query, error);
    }
    return true;
}
bool sanitizeSoundCuesForPackage(const QSqlDatabase& database, QString* error)
{
    QList<SoundCueDraft> cues;
    if (!loadSoundCues(database, &cues, error)) return false;
    for (auto& cue : cues) if (!cue.shotId.isEmpty()) {
        cue.shotId.clear(); cue.positionUnresolved = true;
    }
    return saveSoundCues(database, cues, error);
}
} // 命名空间 sceneforge::project
