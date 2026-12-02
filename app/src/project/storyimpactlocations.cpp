#include "storyimpactlocations.h"
#include <QSqlQuery>
#include <QSqlError>

namespace sceneforge::project {
bool relocateStoryImpacts(QSqlDatabase& db, const ProjectDraft& draft,
                         const QHash<QString, QString>& merged, QString* error)
{
    struct Location { QString episodeId, episodeTitle, sceneId, sceneTitle; };
    QHash<QString, Location> locations;
    QHash<QString, QString> titles;
    for (const auto& episode : draft.episodes) {
        const Location base{episode.id, episode.title, QStringLiteral(""), QStringLiteral("")};
        locations.insert(episode.id, base);
        for (const auto& scene : episode.scenes) {
            auto location = base;
            location.sceneId = scene.id; location.sceneTitle = scene.title;
            locations.insert(scene.id, location);
        }
        const auto add = [&](const auto& items) {
            for (const auto& item : items) locations.insert(item.id, locations.value(item.sceneId, base));
        };
        add(episode.scriptBlocks); add(episode.shots); add(episode.visualReferences);
        for (const auto& shot : episode.shots) titles.insert(shot.id, shot.title);
        for (const auto& ref : episode.visualReferences) titles.insert(ref.id, ref.title);
    }
    QSqlQuery read(db);
    if (!read.exec(QStringLiteral("SELECT impact_id,target_type,episode_id,scene_id,script_block_id,shot_id,visual_reference_id,episode_title,scene_title,shot_title,visual_reference_title FROM story_impact_findings"))) {
        if (error) *error = QStringLiteral("无法读取待更新的影响定位：") + read.lastError().text();
        return false;
    }
    QVariantList records;
    while (read.next()) {
        const auto type = read.value(1).toString();
        const int column = type == "scene" ? 3 : type == "script_block" ? 4 : type == "shot" ? 5 : type == "visual_reference" ? 6 : 2;
        const auto oldId = read.value(column).toString();
        const auto id = merged.value(oldId, oldId);
        if (!locations.contains(id)) continue; // 已删除且没有合并目标的记录仍保留历史定位。
        const auto location = locations.value(id);
        const bool sameTitle = type == "shot" ? read.value(9).toString() == titles.value(id)
            : type == "visual_reference" ? read.value(10).toString() == titles.value(id) : true;
        if (oldId == id && read.value(2).toString() == location.episodeId && read.value(3).toString() == location.sceneId
            && read.value(7).toString() == location.episodeTitle && read.value(8).toString() == location.sceneTitle && sameTitle) continue;
        records.append(QVariantMap{{"id", read.value(0)}, {"type", type}, {"target", id},
            {"episodeId", location.episodeId}, {"episodeTitle", location.episodeTitle},
            {"sceneId", location.sceneId}, {"sceneTitle", location.sceneTitle}});
    }
    read.finish();
    for (const auto& value : records) {
        const auto item = value.toMap();
        const auto type = item.value("type").toString();
        QString extra;
        if (type == "script_block") extra = QStringLiteral(",script_block_id=?");
        if (type == "shot") extra = QStringLiteral(",shot_id=?,shot_title=?");
        if (type == "visual_reference") extra = QStringLiteral(",visual_reference_id=?,visual_reference_title=?");
        QSqlQuery update(db);
        update.prepare(QStringLiteral("UPDATE story_impact_findings SET episode_id=?,episode_title=?,scene_id=?,scene_title=?") + extra + QStringLiteral(" WHERE impact_id=?"));
        for (const auto& key : {"episodeId", "episodeTitle", "sceneId", "sceneTitle"}) update.addBindValue(item.value(key));
        if (!extra.isEmpty()) update.addBindValue(item.value("target"));
        if (type == "shot" || type == "visual_reference") update.addBindValue(titles.value(item.value("target").toString()));
        update.addBindValue(item.value("id"));
        if (!update.exec()) {
            if (error) *error = QStringLiteral("无法更新影响定位：") + update.lastError().text();
            return false;
        }
    }
    // 场次/段落合并后从保留对象继续查看原历史，快照正文不改写。
    for (auto it = merged.cbegin(); it != merged.cend(); ++it) {
        QSqlQuery history(db);
        history.prepare(QStringLiteral("UPDATE content_history SET scope_id=?,summary=? || summary WHERE scope_id=? AND scope_type IN ('scene','script_block')"));
        history.addBindValue(it.value());
        history.addBindValue(QStringLiteral("合并来源 %1：").arg(it.key()));
        history.addBindValue(it.key());
        if (!history.exec()) {
            if (error) *error = QStringLiteral("无法保留合并对象的历史。");
            return false;
        }
    }
    return true;
}
}
