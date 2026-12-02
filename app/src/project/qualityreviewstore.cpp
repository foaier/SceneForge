#include "qualityreviewstore.h"

#include <QDateTime>
#include <QRegularExpression>
#include <QSqlError>
#include <QSqlQuery>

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
} // 命名空间 sceneforge::project
