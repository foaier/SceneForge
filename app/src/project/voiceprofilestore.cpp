#include "voiceprofilestore.h"
#include "speechselection.h"

#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
bool reportFailure(const QSqlQuery& query, QString* error)
{
    if (error) *error = QStringLiteral("角色声音设定存取失败：") + query.lastError().text();
    return false;
}
} // 匿名命名空间

bool createVoiceProfileTable(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("CREATE TABLE voice_profiles ("
        "profile_id TEXT PRIMARY KEY, character_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, "
        "episode_id TEXT REFERENCES episodes(episode_id) ON DELETE CASCADE, language TEXT NOT NULL, settings_json TEXT NOT NULL)")))
        return reportFailure(query, error);
    if (!query.exec(QStringLiteral("CREATE UNIQUE INDEX voice_profiles_scope ON voice_profiles "
        "(character_id, COALESCE(episode_id,''), language COLLATE NOCASE)"))) return reportFailure(query, error);
    return true;
}

bool loadVoiceProfiles(const QSqlDatabase& database, QList<VoiceProfileDraft>* profiles, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT profile_id, character_id, episode_id, language, settings_json "
                                   "FROM voice_profiles ORDER BY rowid"))) return reportFailure(query, error);
    QList<VoiceProfileDraft> loaded;
    while (query.next()) {
        const auto json = QJsonDocument::fromJson(query.value(4).toString().toUtf8());
        if (!json.isObject()) {
            if (error) *error = QStringLiteral("角色声音设定内容已损坏，原数据库已保留。");
            return false;
        }
        auto settings = json.object().toVariantMap();
        QVariantMap selection;
        if (settings.contains("speechSelection")) {
            const auto saved = settings.take("speechSelection");
            selection = saved.toMap();
            if (saved.metaType().id() != QMetaType::QVariantMap || selection.isEmpty() || !validateSpeechSelection(selection, error)) {
                if (error) *error = QStringLiteral("角色的系统声音选择记录损坏，原数据已保留。"); return false;
            }
        }
        loaded.append({query.value(0).toString(), query.value(1).toString(), query.value(2).toString(),
            query.value(3).toString(), settings, selection});
    }
    if (query.lastError().isValid()) return reportFailure(query, error);
    *profiles = loaded;
    return true;
}

bool saveVoiceProfiles(const QSqlDatabase& database, const QList<VoiceProfileDraft>& profiles, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("DELETE FROM voice_profiles"))) return reportFailure(query, error);
    for (const auto& profile : profiles) {
        query.prepare(QStringLiteral("INSERT INTO voice_profiles(profile_id,character_id,episode_id,language,settings_json) "
                                      "VALUES(?,?,?,?,?)"));
        query.addBindValue(profile.id);
        query.addBindValue(profile.characterId);
        query.addBindValue(profile.episodeId.isEmpty() ? QVariant{} : QVariant(profile.episodeId));
        query.addBindValue(profile.language);
        auto settings = profile.settings;
        // 存储在已有 JSON 中的独立对象，文字设定编辑器不能把它作为自由描述覆盖。
        if (!profile.speechSelection.isEmpty()) settings.insert("speechSelection", profile.speechSelection);
        query.addBindValue(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(settings)).toJson(QJsonDocument::Compact)));
        if (!query.exec()) return reportFailure(query, error);
    }
    return true;
}
} // 命名空间 sceneforge::project
