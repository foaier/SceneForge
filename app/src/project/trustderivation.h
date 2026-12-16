#pragma once
#include <QString>
namespace sceneforge::project {
bool preserveTrustDerivation(const QString& source, const QString& destination, const QString& sha256, QString* error);
}
