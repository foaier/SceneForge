#include "editsequencestore.h"
#include "editsequencehistorystore.h"
#include "editsequencecodec.h"
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSqlError>
#include <QSqlQuery>

namespace sceneforge::project {
namespace {
bool validateLegacySequenceFormat(const QSqlDatabase& database, int maximumFormat, QString* error)
{
    const auto fail = [&](const QString& text) { if (error) *error = text; return false; };
    const auto legacy = [maximumFormat](const QJsonObject& sequence) {
        const auto version = sequence.value("formatVersion").toInt(-1);
        EditSequenceDraft decoded;
        return version >= 1 && version <= maximumFormat && (maximumFormat >= 3 || !sequence.contains("channels"))
            && decodeEditSequence(QJsonDocument(sequence).toJson(QJsonDocument::Compact), &decoded, nullptr);
    };
    QList<EditSequenceDraft> sequences;
    if (!loadEditSequences(database, &sequences, error)) return false;
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT data_json FROM edit_sequence_versions"))) return fail(query.lastError().text());
    while (query.next()) if (!legacy(QJsonDocument::fromJson(query.value(0).toString().toUtf8()).object()))
        return fail(QStringLiteral("旧版剪辑包含未来规格字段，原数据库未升级。"));
    if (query.lastError().isValid()) return fail(query.lastError().text());
    query.finish();
    if (!query.exec(QStringLiteral("SELECT count(*) FROM edit_sequence_versions v LEFT JOIN episodes e "
        "ON v.episode_id=e.episode_id WHERE e.episode_id IS NULL")) || !query.next()) return fail(query.lastError().text());
    if (query.value(0).toLongLong()) return fail(QStringLiteral("剪辑版本所属剧集缺失，未执行规格升级。"));
    query.finish();
    if (database.tables().contains(QStringLiteral("edit_sequence_history"))) {
        if (!validateStoredSequenceHistories(database, sequences, error)) return false;
        if (!query.exec(QStringLiteral("SELECT data_json FROM edit_sequence_history"))) return fail(query.lastError().text());
        while (query.next()) {
            const auto document = QJsonDocument::fromJson(query.value(0).toString().toUtf8()).object();
            for (const auto& entry : document.value("entries").toArray())
                if (!legacy(entry.toObject().value("sequence").toObject()))
                    return fail(QStringLiteral("旧版剪辑历史包含未来规格字段，原数据库未升级。"));
        }
        if (query.lastError().isValid()) return fail(query.lastError().text());
    }
    // 作品快照独立保留过去的剪辑，即使当前版本和剪辑撤销历史已不含图片，也须检查。
    if (database.tables().contains(QStringLiteral("content_history"))) {
        query.finish();
        if (!query.exec(QStringLiteral("SELECT snapshot_json FROM content_history WHERE scope_type='project'")))
            return fail(query.lastError().text());
        while (query.next()) {
            const auto document = QJsonDocument::fromJson(query.value(0).toString().toUtf8());
            if (!document.isObject()) return fail(QStringLiteral("作品历史快照损坏，原数据库未升级。"));
            const auto snapshot = document.object();
            if (!snapshot.contains("editSequences")) continue;
            if (!snapshot["editSequences"].isArray()) return fail(QStringLiteral("作品历史的剪辑列表损坏，原数据库未升级。"));
            for (const auto& sequence : snapshot["editSequences"].toArray())
                if (!sequence.isObject() || !legacy(sequence.toObject()))
                    return fail(QStringLiteral("作品历史中的剪辑包含未来规格字段，原数据库未升级。"));
        }
        if (query.lastError().isValid()) return fail(query.lastError().text());
    }
    // 新规格有默认值，无须重写旧快照。外层事务仅升级版本并保留迁移前备份。
    return true;
}
}
bool validatePreSequenceFormat(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 2, error); }
bool validatePreSequenceTiming(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 3, error); }
bool validatePreSequenceAnnotations(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 4, error); }
bool validatePreSequenceGroups(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 5, error); }
bool validatePreSubtitlePresentation(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 6, error); }
bool validatePreSubtitleOrigin(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 7, error); }
bool validatePreSequenceGraphics(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 8, error); }
bool validatePreSequenceImages(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 9, error); }
bool validatePreSequenceLocks(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 10, error); }
bool validatePreSequenceWindows(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 11, error); }
bool validatePreSequenceHandles(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 12, error); }
bool validatePreSequenceSynchronization(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 13, error); }
bool validatePreSequenceProduction(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 14, error); }
bool validatePreSequenceMulticam(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 15, error); }
bool validatePreSequenceVideoEffects(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 16, error); }
bool validatePreSequenceVideoRetime(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 17, error); }
bool validatePreSequenceVideoTransitions(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 18, error); }
bool validatePreSequenceColorGrade(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 19, error); }
bool validatePreSequenceVideoMask(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 20, error); }
bool validatePreSequenceChromaKey(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 21, error); }
bool validatePreSequenceImageFilters(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 22, error); }
bool validatePreSequenceMotion(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 23, error); }
bool validatePreGraphicAnimation(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 24, error); }
bool validatePreSequenceSubtitleStyle(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 25, error); }
bool validatePreSequenceAudioAutomation(const QSqlDatabase& database, QString* error)
{ return validateLegacySequenceFormat(database, 26, error); }
} // 命名空间 sceneforge::project
