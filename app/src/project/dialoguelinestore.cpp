#include "dialoguelinestore.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonArray>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
bool failed(const QSqlQuery& query, QString* error)
{
    if (error) *error = QStringLiteral("对白存取失败：") + query.lastError().text();
    return false;
}
} // 匿名命名空间
bool createDialogueLineTable(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("CREATE TABLE dialogue_lines (line_id TEXT PRIMARY KEY, "
        "episode_id TEXT NOT NULL REFERENCES episodes(episode_id) ON DELETE CASCADE, data_json TEXT NOT NULL)")))
        return failed(query, error);
    return true;
}
bool loadDialogueLines(const QSqlDatabase& database, QList<DialogueLineDraft>* lines, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT line_id,episode_id,data_json FROM dialogue_lines ORDER BY rowid"))) return failed(query, error);
    QList<DialogueLineDraft> loaded;
    while (query.next()) {
        const auto json = QJsonDocument::fromJson(query.value(2).toString().toUtf8());
        DialogueLineDraft line;
        if (!json.isObject() || !decodeDialogueLine(json.object().toVariantMap(), &line, error)
            || line.id != query.value(0).toString() || line.episodeId != query.value(1).toString()) {
            if (error) *error = QStringLiteral("对白记录损坏或身份不一致，原数据库已保留。");
            return false;
        }
        loaded.append(line);
    }
    if (query.lastError().isValid()) return failed(query, error);
    *lines = std::move(loaded);
    return true;
}
bool saveDialogueLines(const QSqlDatabase& database, const QList<DialogueLineDraft>& lines, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("DELETE FROM dialogue_lines"))) return failed(query, error);
    for (const auto& line : lines) {
        query.prepare(QStringLiteral("INSERT INTO dialogue_lines(line_id,episode_id,data_json) VALUES(?,?,?)"));
        query.addBindValue(line.id);
        query.addBindValue(line.episodeId);
        query.addBindValue(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(dialogueLineMap(line))).toJson(QJsonDocument::Compact)));
        if (!query.exec()) return failed(query, error);
    }
    return true;
}
bool sanitizeDialogueAudioForPackage(const QSqlDatabase& database, bool includeBible, bool includeStoryboard, QString* error)
{
    if (includeBible && includeStoryboard) return true;
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT line_id,data_json FROM dialogue_lines"))) return failed(query, error);
    QList<QPair<QString, QString>> updates;
    while (query.next()) {
        auto json = QJsonDocument::fromJson(query.value(1).toString().toUtf8()).object();
        if (!json.contains("audioCandidates")) continue;
        QJsonArray filtered;
        for (const auto& value : json.value("audioCandidates").toArray()) {
            auto audio = value.toObject();
            if (!includeBible) {
                auto snapshot = audio.value("inputSnapshot").toObject();
                snapshot.insert("characterId", QStringLiteral(""));
                snapshot.insert("voiceSettings", QJsonObject{});
                snapshot.remove("speechSelection");
                if (snapshot.value("speakerKind") == "character") snapshot.insert("speakerKind", "unassigned");
                audio.insert("inputSnapshot", snapshot);
                auto link = audio.value("mediaLink").toObject();
                if (!link.isEmpty()) {
                    auto input = link.value("input").toObject();
                    input.insert("characterId", QStringLiteral(""));
                    if (input.value("speakerKind") == "character") input.insert("speakerKind", "unassigned");
                    link.insert("input", input); link.insert("reviewRequired", true); audio.insert("mediaLink", link);
                }
            }
            if (!includeStoryboard && !audio.value("shotId").toString().isEmpty()) {
                audio.insert("shotId", QStringLiteral("")); audio.insert("positionUnresolved", true);
            }
            // 筛选旧版资料包时不能提前写入后续 schema 字段，否则恢复后的迁移会误判冲突。
            if (!includeStoryboard && audio.contains("mediaLink")) audio.insert("mediaLink", QJsonObject{});
            filtered.append(audio);
        }
        json.insert("audioCandidates", filtered);
        updates.append({query.value(0).toString(), QString::fromUtf8(QJsonDocument(json).toJson(QJsonDocument::Compact))});
    }
    if (query.lastError().isValid()) return failed(query, error);
    query.finish();
    for (const auto& update : updates) {
        query.prepare(QStringLiteral("UPDATE dialogue_lines SET data_json=? WHERE line_id=?"));
        query.addBindValue(update.second); query.addBindValue(update.first);
        if (!query.exec()) return failed(query, error);
    }
    if (!includeStoryboard && !query.exec(QStringLiteral("UPDATE content_history SET snapshot_json=json_remove(snapshot_json,'$.dialogueLines') WHERE scope_type='project'"))) return failed(query, error);
    return true;
}
} // 命名空间 sceneforge::project
