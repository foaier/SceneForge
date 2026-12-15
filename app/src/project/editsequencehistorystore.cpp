#include "editsequencehistorystore.h"
#include "editsequencestore.h"
#include "projectrepository.h"
#include <QHash>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
constexpr qint64 maximumTotalBytes = 256LL * 1024 * 1024;
bool fail(QString* error, const QString& message)
{ if (error) *error = message; return false; }
bool sqlFailed(const QSqlQuery& query, QString* error)
{ return fail(error, QStringLiteral("剪辑历史存取失败：") + query.lastError().text()); }
bool write(const QSqlDatabase& database, const SequenceEditHistory& history, const EditSequenceDraft& sequence, QString* error)
{
    QByteArray bytes;
    if (!encodeSequenceHistory(history, sequence, &bytes, error)) return false;
    QSqlQuery query(database);
    query.prepare(QStringLiteral("INSERT INTO edit_sequence_history(version_id,data_json) VALUES(?,?) "
        "ON CONFLICT(version_id) DO UPDATE SET data_json=excluded.data_json"));
    query.addBindValue(history.versionId); query.addBindValue(QString::fromUtf8(bytes));
    return query.exec() || sqlFailed(query, error);
}
QString summary(const EditSequenceDraft& before, const EditSequenceDraft& after)
{
    QStringList changes;
    if (before.name != after.name) changes.append(QStringLiteral("版本名称"));
    if (before.language != after.language) changes.append(QStringLiteral("语言"));
    if (before.width != after.width || before.height != after.height || before.frameRate != after.frameRate) changes.append(QStringLiteral("画面规格"));
    if (before.channels != after.channels) changes.append(QStringLiteral("声音声道"));
    if (before.videoTracks != after.videoTracks) changes.append(QStringLiteral("画面轨道与片段"));
    if (before.graphicTracks != after.graphicTracks) changes.append(QStringLiteral("标题、形状与图形轨道"));
    if (before.audioTracks != after.audioTracks) changes.append(QStringLiteral("声音轨道与片段"));
    if (before.subtitleBindings != after.subtitleBindings) changes.append(QStringLiteral("字幕映射"));
    if (before.episodeId != after.episodeId) changes.append(QStringLiteral("剧集归属"));
    return changes.isEmpty() ? QStringLiteral("剪辑版本更新") : QStringLiteral("更新：") + changes.join(QStringLiteral("、"));
}
}
bool createSequenceHistoryTable(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    // 正式版本在现有保存流程中整体替换；显式验证和清理归属，避免中间 DELETE 级联丢失历史。
    return query.exec(QStringLiteral("CREATE TABLE edit_sequence_history(version_id TEXT PRIMARY KEY, data_json TEXT NOT NULL)"))
        || sqlFailed(query, error);
}
bool readSequenceHistory(const QSqlDatabase& database, const EditSequenceDraft& sequence, SequenceEditHistory* history, QString* error)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral("SELECT length(CAST(data_json AS BLOB)),data_json FROM edit_sequence_history WHERE version_id=?"));
    query.addBindValue(sequence.versionId);
    if (!query.exec()) return sqlFailed(query, error);
    if (!query.next()) return fail(error, QStringLiteral("该剪辑版本缺少历史记录，未自动建立替代历史。"));
    if (query.value(0).toLongLong() > 64LL * 1024 * 1024) return fail(error, QStringLiteral("剪辑历史记录超过读取上限。"));
    return decodeSequenceHistory(query.value(1).toString().toUtf8(), sequence, history, error);
}
bool validateStoredSequenceHistories(const QSqlDatabase& database, const QList<EditSequenceDraft>& sequences, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT count(*),coalesce(sum(length(CAST(data_json AS BLOB))),0) FROM edit_sequence_history")) || !query.next())
        return sqlFailed(query, error);
    if (query.value(0).toLongLong() != sequences.size() || query.value(1).toLongLong() > maximumTotalBytes)
        return fail(error, QStringLiteral("作品剪辑历史归属不完整或总量超过 256 MiB，原记录已保留。"));
    for (const auto& sequence : sequences) {
        SequenceEditHistory history;
        if (!readSequenceHistory(database, sequence, &history, error)) return false;
    }
    return true;
}
bool saveSequenceHistories(const QSqlDatabase& database, const QList<EditSequenceDraft>& previous,
    const QList<EditSequenceDraft>& current, const SequenceHistoryMove* move, QString* error)
{
    QHash<QString, EditSequenceDraft> originals;
    for (const auto& sequence : previous) originals.insert(sequence.versionId, sequence);
    bool moved = false;
    for (const auto& sequence : current) {
        SequenceEditHistory history;
        const auto before = originals.constFind(sequence.versionId);
        if (before != originals.cend()) {
            if (!readSequenceHistory(database, *before, &history, error)) return false;
            if (move && move->versionId == sequence.versionId) {
                if (!moveSequenceHistory(&history, *move, sequence, error)) return false;
                moved = true;
            } else {
                if (sameSequenceContent(*before, sequence)) continue;
                if (move) return fail(error, QStringLiteral("一次撤销/重做不能同时修改其他剪辑版本。"));
                // 合集迁移版本归属时同步历史归属，仍保留每次剪辑的内容和分支。
                if (before->episodeId != sequence.episodeId)
                    for (auto& entry : history.entries) entry.sequence.episodeId = sequence.episodeId;
                if (!appendSequenceHistory(&history, sequence, summary(*before, sequence), error)) return false;
            }
        } else {
            if (move) return fail(error, QStringLiteral("撤销/重做不能创建其他剪辑版本。"));
            if (!appendSequenceHistory(&history, sequence, sequence.parentVersionId.isEmpty()
                    ? QStringLiteral("初始剪辑版本") : QStringLiteral("独立副本起点（原版本历史继续保留）"), error)) return false;
        }
        if (!write(database, history, sequence, error)) return false;
    }
    if (move && !moved) return fail(error, QStringLiteral("撤销/重做目标版本已不存在。"));
    QSqlQuery remove(database);
    for (const auto& before : previous) {
        bool exists = false;
        for (const auto& sequence : current) if (sequence.versionId == before.versionId) { exists = true; break; }
        if (exists) continue;
        if (move) return fail(error, QStringLiteral("撤销/重做不能删除其他剪辑版本。"));
        remove.prepare(QStringLiteral("DELETE FROM edit_sequence_history WHERE version_id=?"));
        remove.addBindValue(before.versionId);
        if (!remove.exec()) return sqlFailed(remove, error);
    }
    return validateStoredSequenceHistories(database, current, error);
}
bool migrateSequenceHistories(const QSqlDatabase& database, QString* error)
{
    QList<EditSequenceDraft> sequences;
    if (!loadEditSequences(database, &sequences, error)) return false;
    QSqlQuery owner(database);
    for (const auto& sequence : sequences) {
        owner.prepare(QStringLiteral("SELECT 1 FROM episodes WHERE episode_id=?")); owner.addBindValue(sequence.episodeId);
        if (!owner.exec()) return sqlFailed(owner, error);
        if (!owner.next()) return fail(error, QStringLiteral("旧剪辑引用不存在的剧集，未创建历史或升级数据库。"));
    }
    return createSequenceHistoryTable(database, error) && saveSequenceHistories(database, {}, sequences, nullptr, error);
}
bool resetSequenceHistoriesForPackage(const QSqlDatabase& database,
    const QList<EditSequenceDraft>& sequences, QString* error)
{
    QSqlQuery remove(database);
    if (!remove.exec(QStringLiteral("DELETE FROM edit_sequence_history"))) return sqlFailed(remove, error);
    return saveSequenceHistories(database, {}, sequences, nullptr, error);
}
bool ProjectRepository::editSequenceHistory(const EditSequenceDraft& sequence, SequenceEditHistory* history, QString* error) const
{
    if (!hasOpenProject()) return fail(error, QStringLiteral("请先打开作品。"));
    return readSequenceHistory(m_database, sequence, history, error);
}
} // 命名空间 sceneforge::project
