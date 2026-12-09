#include "qualityreviewstore.h"

#include <QDateTime>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>

namespace sceneforge::project {
namespace {
void fail(QString* error, const QString& message)
{
    if (error) *error = message;
}
bool validReview(const QString& id, const QString& status, const QString& reason)
{
    static const QRegularExpression validId(QStringLiteral("^[0-9a-f]{64}$"));
    return validId.match(id).hasMatch()
        && ((status == QStringLiteral("intentional") && !reason.trimmed().isEmpty())
            || ((status.isEmpty() || status == QStringLiteral("ignored") || status == QStringLiteral("addressed"))
                && reason.isEmpty()));
}
QString tableSql(const QString& name)
{
    // 表名仅来自本文件内的固定常量，不接受作品或用户输入。
    return QStringLiteral("CREATE TABLE %1 (finding_id TEXT PRIMARY KEY, "
        "status TEXT NOT NULL CHECK(status IN ('ignored', 'addressed', 'intentional')), "
        "review_reason TEXT NOT NULL DEFAULT '', updated_at TEXT NOT NULL, "
        "CHECK((status='intentional' AND length(trim(review_reason))>0) "
        "OR (status<>'intentional' AND review_reason='')))").arg(name);
}
bool execute(QSqlDatabase& database, const QString& sql, QString* error)
{
    QSqlQuery query(database);
    if (query.exec(sql)) return true;
    fail(error, QStringLiteral("无法建立质量复核记录：") + query.lastError().text());
    return false;
}
} // 匿名命名空间

bool createQualityReviewTable(QSqlDatabase& database, QString* error)
{
    return execute(database, tableSql(QStringLiteral("quality_finding_reviews")), error);
}

bool migrateQualityReviewTable(QSqlDatabase& database, QString* error)
{
    return execute(database, tableSql(QStringLiteral("quality_finding_reviews_v16")), error)
        && execute(database, QStringLiteral("INSERT INTO quality_finding_reviews_v16 "
            "(finding_id,status,review_reason,updated_at) SELECT finding_id,status,'',updated_at FROM quality_finding_reviews"), error)
        && execute(database, QStringLiteral("DROP TABLE quality_finding_reviews"), error)
        && execute(database, QStringLiteral("ALTER TABLE quality_finding_reviews_v16 RENAME TO quality_finding_reviews"), error);
}

QVariantMap loadQualityReviews(const QSqlDatabase& database, QString* error)
{
    QSqlQuery query(database);
    if (!query.exec(QStringLiteral("SELECT finding_id,status,review_reason FROM quality_finding_reviews"))) {
        fail(error, QStringLiteral("无法读取质量复核记录：") + query.lastError().text());
        return {};
    }
    QVariantMap reviews;
    while (query.next()) {
        const auto id = query.value(0).toString();
        const auto status = query.value(1).toString();
        const auto reason = query.value(2).toString();
        if (query.isNull(0) || query.isNull(1) || query.isNull(2) || status.isEmpty() || !validReview(id, status, reason)) {
            fail(error, QStringLiteral("质量复核记录格式无效，请核对作品备份；未将损坏记录视为已确认。"));
            return {};
        }
        reviews.insert(id, QVariantMap{{"status", status}, {"reviewReason", reason}});
    }
    if (error) error->clear();
    return reviews;
}

bool writeQualityReview(const QSqlDatabase& database, const QString& findingId,
                        const QString& status, const QString& reason, QString* error)
{
    const auto normalized = reason.trimmed();
    if (!validReview(findingId, status, normalized)) {
        fail(error, QStringLiteral("质量提示处理状态或理由无效；标记有意变化必须填写理由。"));
        return false;
    }
    QSqlQuery query(database);
    if (status.isEmpty()) {
        query.prepare(QStringLiteral("DELETE FROM quality_finding_reviews WHERE finding_id=?"));
        query.addBindValue(findingId);
    } else {
        query.prepare(QStringLiteral("INSERT INTO quality_finding_reviews(finding_id,status,review_reason,updated_at) "
            "VALUES(?,?,?,?) ON CONFLICT(finding_id) DO UPDATE SET status=excluded.status, "
            "review_reason=excluded.review_reason, updated_at=excluded.updated_at"));
        query.addBindValue(findingId);
        query.addBindValue(status);
        query.addBindValue(normalized.isEmpty() ? QStringLiteral("") : normalized);
        query.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    }
    if (!query.exec()) {
        fail(error, QStringLiteral("无法保存质量复核记录：") + query.lastError().text());
        return false;
    }
    if (error) error->clear();
    return true;
}
bool createSequenceReviewRunTable(QSqlDatabase& database, QString* error)
{
    return execute(database, QStringLiteral(
        "CREATE TABLE sequence_review_runs ("
        "run_id TEXT PRIMARY KEY, version_id TEXT NOT NULL, revision_id TEXT NOT NULL, "
        "first_frame INTEGER NOT NULL CHECK(first_frame>=0), "
        "end_frame INTEGER NOT NULL CHECK(end_frame>first_frame), "
        "findings_json TEXT NOT NULL CHECK(length(CAST(findings_json AS BLOB))<=4194304), "
        "analysis_json TEXT NOT NULL CHECK(length(CAST(analysis_json AS BLOB))<=131072), "
        "created_at TEXT NOT NULL, UNIQUE(version_id,revision_id,first_frame,end_frame))"), error)
        && execute(database, QStringLiteral(
            "CREATE INDEX sequence_review_runs_version ON sequence_review_runs(version_id,revision_id,first_frame,end_frame)"), error);
}

bool writeSequenceReviewRun(QSqlDatabase& database, const QString& versionId, const QString& revisionId,
    qint64 firstFrame, qint64 endFrame, const QVariantList& findings, const QVariantMap& analysis, QString* error)
{
    static constexpr qint64 maximumFrame = 86400LL * 240;
    const auto validUuid = [](const QString& value) {
        const auto parsed = QUuid::fromString(value);
        return !parsed.isNull() && parsed.toString(QUuid::WithoutBraces) == value;
    };
    if (!validUuid(versionId) || !validUuid(revisionId) || firstFrame < 0 || endFrame <= firstFrame
        || endFrame > maximumFrame || findings.size() > 200) {
        fail(error, QStringLiteral("成片问题检查批次的身份、区间或提示数量无效。"));
        return false;
    }
    QJsonArray encodedFindings;
    static const QRegularExpression validFindingId(QStringLiteral("^[0-9a-f]{64}$"));
    for (const auto& entry : findings) {
        const auto finding = entry.toMap();
        const auto id = finding.value(QStringLiteral("id")).toString();
        const auto category = finding.value(QStringLiteral("category")).toString();
        const auto first = finding.value(QStringLiteral("firstFrame")).toLongLong();
        const auto end = finding.value(QStringLiteral("endFrame")).toLongLong();
        if (!validFindingId.match(id).hasMatch() || (category != QStringLiteral("audio") && category != QStringLiteral("video"))
            || finding.value(QStringLiteral("message")).toString().isEmpty() || first < 0 || end <= first
            || first >= endFrame || end <= firstFrame) {
            fail(error, QStringLiteral("成片问题检查批次中包含无效或超出所选区间的提示。"));
            return false;
        }
        encodedFindings.append(QJsonObject::fromVariantMap(finding));
    }
    const auto findingsJson = QJsonDocument(encodedFindings).toJson(QJsonDocument::Compact);
    const auto analysisJson = QJsonDocument(QJsonObject::fromVariantMap(analysis)).toJson(QJsonDocument::Compact);
    if (findingsJson.size() > 1024 * 1024 || analysisJson.size() > 128 * 1024) {
        fail(error, QStringLiteral("成片问题检查批次超过单次存储限制。"));
        return false;
    }
    if (!database.transaction()) {
        fail(error, QStringLiteral("无法开始成片问题批次保存：") + database.lastError().text());
        return false;
    }
    QSqlQuery remove(database);
    remove.prepare(QStringLiteral("DELETE FROM sequence_review_runs WHERE version_id=? AND revision_id=? AND first_frame=? AND end_frame=?"));
    remove.addBindValue(versionId); remove.addBindValue(revisionId); remove.addBindValue(firstFrame); remove.addBindValue(endFrame);
    if (!remove.exec()) {
        database.rollback(); fail(error, QStringLiteral("无法替换同区间的成片问题批次：") + remove.lastError().text()); return false;
    }
    QSqlQuery limits(database);
    limits.prepare(QStringLiteral("SELECT count(*),COALESCE(sum(length(CAST(findings_json AS BLOB))+length(CAST(analysis_json AS BLOB))),0) "
        "FROM sequence_review_runs WHERE version_id=? AND revision_id=?"));
    limits.addBindValue(versionId); limits.addBindValue(revisionId);
    if (!limits.exec() || !limits.next()) {
        database.rollback(); fail(error, QStringLiteral("无法检查版本问题工作台容量：") + limits.lastError().text()); return false;
    }
    if (limits.value(0).toInt() >= 512 || limits.value(1).toLongLong() + findingsJson.size() + analysisJson.size() > 64LL * 1024 * 1024) {
        database.rollback(); fail(error, QStringLiteral("此版本的问题工作台已达到 512 个区间或 64 MiB 上限；现有检查结果未修改。")); return false;
    }
    QSqlQuery insert(database);
    insert.prepare(QStringLiteral("INSERT INTO sequence_review_runs(run_id,version_id,revision_id,first_frame,end_frame,findings_json,analysis_json,created_at) "
        "VALUES(?,?,?,?,?,?,?,?)"));
    insert.addBindValue(QUuid::createUuid().toString(QUuid::WithoutBraces)); insert.addBindValue(versionId); insert.addBindValue(revisionId);
    insert.addBindValue(firstFrame); insert.addBindValue(endFrame); insert.addBindValue(QString::fromUtf8(findingsJson));
    insert.addBindValue(QString::fromUtf8(analysisJson)); insert.addBindValue(QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs));
    if (!insert.exec()) {
        database.rollback(); fail(error, QStringLiteral("无法保存成片问题检查批次：") + insert.lastError().text()); return false;
    }
    if (!database.commit()) {
        const auto message = database.lastError().text(); database.rollback(); fail(error, QStringLiteral("无法提交成片问题检查批次：") + message); return false;
    }
    if (error) error->clear();
    return true;
}

QVariantMap loadSequenceReviewWorkspace(const QSqlDatabase& database, const QString& versionId,
    const QString& revisionId, QString* error)
{
    QSqlQuery query(database);
    query.prepare(QStringLiteral("SELECT run_id,first_frame,end_frame,findings_json,analysis_json,created_at "
        "FROM sequence_review_runs WHERE version_id=? AND revision_id=? ORDER BY first_frame,end_frame,created_at,run_id"));
    query.addBindValue(versionId); query.addBindValue(revisionId);
    if (!query.exec()) { fail(error, QStringLiteral("无法读取版本问题工作台：") + query.lastError().text()); return {}; }
    QVariantList runs, findings;
    QHash<QString, qsizetype> findingIndexes;
    while (query.next()) {
        if (runs.size() >= 512) { fail(error, QStringLiteral("版本问题工作台超过可读取的检查区间上限。")); return {}; }
        if (query.value(0).isNull() || query.value(1).isNull() || query.value(2).isNull()
            || query.value(3).isNull() || query.value(4).isNull() || query.value(5).isNull()) {
            fail(error, QStringLiteral("版本问题工作台中存在损坏的检查批次。")); return {};
        }
        const auto findingDocument = QJsonDocument::fromJson(query.value(3).toByteArray());
        const auto analysisDocument = QJsonDocument::fromJson(query.value(4).toByteArray());
        if (!findingDocument.isArray() || !analysisDocument.isObject()) {
            fail(error, QStringLiteral("版本问题工作台中存在无法读取的检查明细。")); return {};
        }
        const auto runFirst = query.value(1).toLongLong(), runEnd = query.value(2).toLongLong();
        if (runFirst < 0 || runEnd <= runFirst || runEnd > 86400LL * 240) {
            fail(error, QStringLiteral("版本问题工作台中存在无效的检查区间。")); return {};
        }
        QVariantList runFindings;
        for (const auto& value : findingDocument.array()) {
            if (!value.isObject()) { fail(error, QStringLiteral("版本问题工作台中的提示明细格式无效。")); return {}; }
            auto finding = value.toObject().toVariantMap();
            const auto id = finding.value(QStringLiteral("id")).toString();
            const auto first = finding.value(QStringLiteral("firstFrame")).toLongLong();
            const auto end = finding.value(QStringLiteral("endFrame")).toLongLong();
            if (!QRegularExpression(QStringLiteral("^[0-9a-f]{64}$")).match(id).hasMatch()
                || first < 0 || end <= first || first >= runEnd || end <= runFirst) {
                fail(error, QStringLiteral("版本问题工作台中的提示身份或帧位置无效。")); return {};
            }
            finding.insert(QStringLiteral("runFirstFrame"), runFirst); finding.insert(QStringLiteral("runEndFrame"), runEnd);
            runFindings.append(finding);
            if (findingIndexes.contains(id)) {
                auto previous = findings[findingIndexes.value(id)].toMap();
                auto ranges = previous.value(QStringLiteral("checkedRanges")).toList();
                ranges.append(QVariantMap{{QStringLiteral("firstFrame"),runFirst},{QStringLiteral("endFrame"),runEnd}});
                previous.insert(QStringLiteral("checkedRanges"), ranges); findings[findingIndexes.value(id)] = previous;
            } else {
                finding.insert(QStringLiteral("checkedRanges"), QVariantList{QVariantMap{{QStringLiteral("firstFrame"),runFirst},{QStringLiteral("endFrame"),runEnd}}});
                findingIndexes.insert(id, findings.size()); findings.append(finding);
            }
        }
        runs.append(QVariantMap{{QStringLiteral("id"),query.value(0).toString()},{QStringLiteral("firstFrame"),runFirst},
            {QStringLiteral("endFrame"),runEnd},{QStringLiteral("createdAt"),query.value(5).toString()},
            {QStringLiteral("findingCount"),runFindings.size()},{QStringLiteral("findings"),runFindings},
            {QStringLiteral("analysis"),analysisDocument.object().toVariantMap()}});
    }
    if (error) error->clear();
    return {{QStringLiteral("versionId"),versionId},{QStringLiteral("revisionId"),revisionId},
        {QStringLiteral("runs"),runs},{QStringLiteral("findings"),findings},{QStringLiteral("findingCount"),findings.size()}};
}
} // 命名空间 sceneforge::project
