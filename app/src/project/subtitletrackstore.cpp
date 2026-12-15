#include "subtitletrackstore.h"
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace sceneforge::project {
namespace {
bool failed(const QSqlQuery& query, QString* error)
{ if (error) *error = QStringLiteral("字幕轨存取失败：") + query.lastError().text(); return false; }
}
bool createSubtitleTrackTable(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    return query.exec(QStringLiteral("CREATE TABLE subtitle_tracks(track_id TEXT PRIMARY KEY, episode_id TEXT NOT NULL "
        "REFERENCES episodes(episode_id) ON DELETE CASCADE, data_json TEXT NOT NULL)")) || failed(query, error);
}
bool loadSubtitleTracks(const QSqlDatabase& database, QList<SubtitleTrackDraft>* tracks, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT track_id,episode_id,data_json FROM subtitle_tracks ORDER BY rowid"))) return failed(query, error);
    QList<SubtitleTrackDraft> result;
    while (query.next()) {
        const auto json = QJsonDocument::fromJson(query.value(2).toString().toUtf8());
        SubtitleTrackDraft track;
        if (!json.isObject() || !decodeSubtitleTrack(json.object().toVariantMap(), &track, error)
            || track.id != query.value(0).toString() || track.episodeId != query.value(1).toString()) {
            if (error) *error = QStringLiteral("字幕轨内容损坏或身份不一致，原数据已保留。"); return false;
        }
        result.append(track);
    }
    if (query.lastError().isValid()) return failed(query, error);
    *tracks = std::move(result); return true;
}
bool saveSubtitleTracks(const QSqlDatabase& database, const QList<SubtitleTrackDraft>& tracks, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("DELETE FROM subtitle_tracks"))) return failed(query, error);
    for (const auto& track : tracks) {
        query.prepare(QStringLiteral("INSERT INTO subtitle_tracks(track_id,episode_id,data_json) VALUES(?,?,?)"));
        query.addBindValue(track.id); query.addBindValue(track.episodeId);
        query.addBindValue(QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(subtitleTrackMap(track))).toJson(QJsonDocument::Compact)));
        if (!query.exec()) return failed(query, error);
    }
    return true;
}
bool sanitizeSubtitlesForPackage(const QSqlDatabase& database, bool story, bool bible, bool storyboard, bool versions, QString* error,
    bool restrictLanguages, const QStringList& languages)
{
    if (!database.tables().contains(QStringLiteral("subtitle_tracks"))) return true;
    QList<SubtitleTrackDraft> tracks;
    if (!loadSubtitleTracks(database, &tracks, error)) return false;
    if (!story) tracks.clear();
    else {
        if (restrictLanguages) {
            QSet<QString> allowed;
            for (const auto& language : languages) allowed.insert(language.trimmed().toCaseFolded());
            tracks.removeIf([&](const auto& track) {
                return !allowed.contains(track.language.trimmed().toCaseFolded());
            });
        }
        QSet<QString> retainedLines;
        QSqlQuery query(database);
        if (!query.exec(QStringLiteral("SELECT line_id FROM dialogue_lines"))) return failed(query, error);
        while (query.next()) retainedLines.insert(query.value(0).toString());
        if (query.lastError().isValid()) return failed(query, error);
        for (auto& track : tracks) {
            if (restrictLanguages || !versions) track.segments.removeIf([&](const auto& segment) {
                return !segment.dialogueId.isEmpty() && !retainedLines.contains(segment.dialogueId);
            });
            if (!storyboard && !track.shotId.isEmpty()) { track.shotId.clear(); track.positionUnresolved = true; }
            if (!bible || !storyboard) for (auto& segment : track.segments) {
                segment.sourceSnapshot.clear(); segment.confirmedRevisionId.clear();
            }
            if (!bible || !storyboard || !versions) track.revisionId = QUuid::createUuid().toString(QUuid::WithoutBraces);
        }
        tracks.removeIf([](const auto& track) { return track.segments.isEmpty(); });
    }
    if (!saveSubtitleTracks(database, tracks, error)) return false;
    if (!story || !bible || !storyboard || !versions) {
        QSqlQuery query(database);
        if (!query.exec(QStringLiteral("UPDATE content_history SET snapshot_json=json_remove(snapshot_json,'$.subtitleTracks') WHERE scope_type='project'"))) return failed(query, error);
    }
    return true;
}
} // 命名空间 sceneforge::project
