#pragma once
#include "projectpackageservice.h"
#include <QSqlDatabase>
#include <QVariantList>
namespace sceneforge::project {
bool captureTrustPackageRecords(const QSqlDatabase& db, QVariantList* records, QString* error);
bool restoreFilteredTrustRecords(const QSqlDatabase& db, const ProjectPackageContents& contents, const QVariantList& records, QString* error);
bool writeTrustPackageReports(const QString& databasePath, const QString& outputRoot, const ProjectPackageContents& contents, QStringList* files, QString* error);
}
