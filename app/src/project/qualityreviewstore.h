#pragma once

#include <QSqlDatabase>
#include <QVariantList>
#include <QVariantMap>

namespace sceneforge::project {

// 建表与升级由作品仓库的外层事务保护；升级前沿用作品迁移备份。
bool createQualityReviewTable(QSqlDatabase& database, QString* error);
bool migrateQualityReviewTable(QSqlDatabase& database, QString* error);
QVariantMap loadQualityReviews(const QSqlDatabase& database, QString* error);
bool writeQualityReview(const QSqlDatabase& database, const QString& findingId,
                        const QString& status, const QString& reason, QString* error);
bool createSequenceReviewRunTable(QSqlDatabase& database, QString* error);
bool writeSequenceReviewRun(QSqlDatabase& database, const QString& versionId, const QString& revisionId,
    qint64 firstFrame, qint64 endFrame, const QVariantList& findings, const QVariantMap& analysis, QString* error);
QVariantMap loadSequenceReviewWorkspace(const QSqlDatabase& database, const QString& versionId,
    const QString& revisionId, QString* error);

} // 命名空间 sceneforge::project
