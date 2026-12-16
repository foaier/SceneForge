#pragma once
#include <QSqlDatabase>
#include <QString>
namespace sceneforge::project {
bool rebindTrustProject(const QSqlDatabase& database, const QString& oldId, const QString& newId, QString* error);
}
