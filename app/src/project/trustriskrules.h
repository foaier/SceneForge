#pragma once
#include <QVariantMap>

namespace sceneforge::project {
QVariantList defaultTrustRiskRules();
bool validateTrustRiskRules(const QVariantList& rules, QString* error);
QVariantList evaluateTrustRisks(const QVariantMap& catalog, const QVariantMap& rights,
                              const QVariantList& rules);
}
