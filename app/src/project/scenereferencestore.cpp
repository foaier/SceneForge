#include "scenereferencestore.h"

#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
bool execute(QSqlDatabase& database, const QString& sql, QString* error)
{
    QSqlQuery query(database);
    if (query.exec(sql)) return true;
    if (error) *error = QStringLiteral("无法升级场次设定关联：") + query.lastError().text();
    return false;
}
} // 匿名命名空间

bool createSceneReferenceTable(QSqlDatabase& database, QString* error)
{
    return execute(database, QStringLiteral("CREATE TABLE scene_bible_items ("
        "scene_id TEXT NOT NULL REFERENCES scenes(scene_id) ON DELETE CASCADE, "
        "item_id TEXT NOT NULL REFERENCES bible_items(item_id) ON DELETE CASCADE, PRIMARY KEY(scene_id,item_id))"), error);
}

bool migrateSceneReferenceSchema(QSqlDatabase& database, QString* error)
{
    // 扩展目标类型时显式保留每一列及原始行顺序，已有复核状态与时间不变。
    const auto columns = QStringLiteral("impact_id,source_item_id,source_item_name,change_summary,target_type,"
        "episode_id,episode_title,scene_id,scene_title,script_block_id,block_type,shot_id,shot_title,"
        "visual_reference_id,visual_reference_title,evidence,assessment_status,review_status,reason,created_at,updated_at");
    return createSceneReferenceTable(database, error)
        && execute(database, QStringLiteral("CREATE TABLE story_impact_findings_v18 ("
            "impact_id TEXT PRIMARY KEY, source_item_id TEXT NOT NULL, source_item_name TEXT NOT NULL, change_summary TEXT NOT NULL, "
            "target_type TEXT NOT NULL CHECK(target_type IN ('script_block','episode','unassessed','unsupported_asset','shot','visual_reference','scene')), "
            "episode_id TEXT NOT NULL DEFAULT '', episode_title TEXT NOT NULL DEFAULT '', scene_id TEXT NOT NULL DEFAULT '', scene_title TEXT NOT NULL DEFAULT '', "
            "script_block_id TEXT NOT NULL DEFAULT '', block_type TEXT NOT NULL DEFAULT '', shot_id TEXT NOT NULL DEFAULT '', shot_title TEXT NOT NULL DEFAULT '', "
            "visual_reference_id TEXT NOT NULL DEFAULT '', visual_reference_title TEXT NOT NULL DEFAULT '', evidence TEXT NOT NULL DEFAULT '', "
            "assessment_status TEXT NOT NULL CHECK(assessment_status IN ('located','unassessed')), "
            "review_status TEXT NOT NULL CHECK(review_status IN ('open','reviewed','intentional')), "
            "reason TEXT NOT NULL DEFAULT '', created_at TEXT NOT NULL, updated_at TEXT NOT NULL)"), error)
        && execute(database, QStringLiteral("INSERT INTO story_impact_findings_v18(%1) SELECT %1 FROM story_impact_findings ORDER BY rowid").arg(columns), error)
        && execute(database, QStringLiteral("DROP TABLE story_impact_findings"), error)
        && execute(database, QStringLiteral("ALTER TABLE story_impact_findings_v18 RENAME TO story_impact_findings"), error)
        && execute(database, QStringLiteral("CREATE INDEX story_impact_source_created ON story_impact_findings(source_item_id,created_at)"), error);
}

bool loadSceneReferences(const QSqlDatabase& database, const QString& sceneId, QStringList* ids, QString* error)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral("SELECT item_id FROM scene_bible_items WHERE scene_id=? ORDER BY item_id"));
    query.addBindValue(sceneId);
    if (!query.exec()) {
        if (error) *error = QStringLiteral("无法读取场次设定关联：") + query.lastError().text();
        return false;
    }
    QStringList result;
    while (query.next()) result.append(query.value(0).toString());
    if (query.lastError().isValid()) {
        if (error) *error = QStringLiteral("场次设定关联未读取完整：") + query.lastError().text();
        return false;
    }
    *ids = result;
    return true;
}

bool saveSceneReferences(const QSqlDatabase& database, const QString& sceneId, const QStringList& ids, QString* error)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral("DELETE FROM scene_bible_items WHERE scene_id=?"));
    query.addBindValue(sceneId);
    if (!query.exec()) {
        if (error) *error = QStringLiteral("无法更新场次设定关联：") + query.lastError().text();
        return false;
    }
    for (const auto& id : ids) {
        query.prepare(QStringLiteral("INSERT INTO scene_bible_items(scene_id,item_id) VALUES(?,?)"));
        query.addBindValue(sceneId);
        query.addBindValue(id);
        if (!query.exec()) {
            if (error) *error = QStringLiteral("无法保存场次设定关联：") + query.lastError().text();
            return false;
        }
    }
    return true;
}
} // 命名空间 sceneforge::project
