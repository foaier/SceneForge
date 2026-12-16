#include "projectcontroller.h"
#include "trustcatalog.h"
#include "trustriskrules.h"
#include <QDateTime>

namespace sceneforge::project {
QVariantMap ProjectController::trustRiskWorkspace() const
{
    if (!hasOpenProject()) return {{"ready", false}, {"error", QStringLiteral("请先打开作品。")}};
    QString error;
    const auto rights = m_repository.trustRecords("trust_rights", &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto key = "project:" + currentProjectId();
    const auto ruleRecord = m_repository.trustRecords("trust_risk_rules", &error).value(key).toMap();
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto rules = ruleRecord.isEmpty() ? defaultTrustRiskRules() : ruleRecord.value("data").toMap().value("rules").toList();
    if (!validateTrustRiskRules(rules, &error)) return {{"ready", false}, {"error", error}};
    const auto catalog = m_repository.trustCatalog(m_draft, &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto basis = trustDigest(QVariantMap{{"projectId", currentProjectId()}, {"catalog", catalog}, {"rights", rights},
        {"rules", rules}, {"ruleRecordId", ruleRecord.value("recordId")}, {"date", QDate::currentDate().toString(Qt::ISODate)}});
    const auto last = m_repository.trustRecords("trust_risk_review", &error).value(key).toMap();
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const auto report = last.value("data").toMap();
    return {{"ready", true}, {"projectId", currentProjectId()}, {"key", key}, {"basisDigest", basis}, {"rules", rules},
        {"ruleRecordId", ruleRecord.value("recordId")}, {"recordId", last.value("recordId")},
        {"current", !last.isEmpty() && report.value("basisDigest") == basis}, {"report", report},
        {"notice", QStringLiteral("检查仅在本机按所选规则匹配已记录内容；画面和声音需查看原素材。结果区分记录事实、规则匹配、模型判断和不确定推测；本检查没有调用模型。不能替代用户、平台或相关专业人员的最终判断。普通提示不阻止编辑、保存或交付。")}};
}

bool ProjectController::saveTrustRiskRules(const QVariantMap& baseline, const QVariantList& rules)
{
    if (!ensureNoPackageTask()) return false;
    const auto current = trustRiskWorkspace(); QString error;
    if (!current.value("ready").toBool() || baseline.value("projectId") != currentProjectId()
        || baseline.value("ruleRecordId") != current.value("ruleRecordId")) {
        setError(QStringLiteral("作品或规则已变化，请重新载入。")); return false;
    }
    if (!validateTrustRiskRules(rules, &error)
        || !m_repository.appendTrustRecord("trust_risk_rules", current.value("key").toString(), {{"rules", rules}},
            current.value("ruleRecordId").toString(), &error)) { setError(error); return false; }
    clearError(); emit draftChanged(); emit historyChanged(); return true;
}

QVariantMap ProjectController::runTrustRiskReview()
{
    if (!ensureNoPackageTask()) return {{"ready", false}, {"error", errorMessage()}};
    const auto current = trustRiskWorkspace();
    if (!current.value("ready").toBool()) { setError(current.value("error").toString()); return current; }
    QString error; const auto rights = m_repository.trustRecords("trust_rights", &error);
    if (!error.isEmpty()) { setError(error); return {{"ready", false}, {"error", error}}; }
    const auto catalog = m_repository.trustCatalog(m_draft, &error);
    if (!error.isEmpty()) return {{"ready", false}, {"error", error}};
    const QVariantMap report{{"basisDigest", current.value("basisDigest")}, {"rules", current.value("rules")},
        {"checkedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)}, {"notice", current.value("notice")},
        {"findings", evaluateTrustRisks(catalog, rights, current.value("rules").toList())}};
    if (!m_repository.appendTrustRecord("trust_risk_review", current.value("key").toString(), report,
        current.value("recordId").toString(), &error)) { setError(error); return {{"ready", false}, {"error", error}}; }
    clearError(); emit historyChanged(); return trustRiskWorkspace();
}

bool ProjectController::reviewTrustRisk(const QVariantMap& baseline, const QString& findingId, const QString& status, const QString& reason)
{
    if (!ensureNoPackageTask()) return false;
    const auto current = trustRiskWorkspace();
    if (!current.value("current").toBool() || baseline.value("basisDigest") != current.value("basisDigest")
        || baseline.value("recordId") != current.value("recordId") || baseline.value("projectId") != currentProjectId()
        || !QStringList{"open", "ignored", "addressed"}.contains(status) || reason.size() > 2000
        || (status != "open" && reason.trimmed().isEmpty())) {
        setError(QStringLiteral("检查依据已变化，或处理缺少理由，请重新检查。")); return false;
    }
    auto report = current.value("report").toMap(); auto findings = report.value("findings").toList(); bool found = false;
    for (auto& value : findings) {
        auto finding = value.toMap(); if (finding.value("id") != findingId) continue;
        finding.insert("status", status); finding.insert("reason", reason.trimmed());
        finding.insert("reviewedAt", QDateTime::currentDateTimeUtc().toString(Qt::ISODateWithMs)); value = finding; found = true;
    }
    if (!found) { setError(QStringLiteral("检查结果中没有所选问题。")); return false; }
    report.insert("findings", findings); report.insert("previousRecordId", current.value("recordId"));
    QString error;
    if (!m_repository.appendTrustRecord("trust_risk_review", current.value("key").toString(), report,
        current.value("recordId").toString(), &error)) { setError(error); return false; }
    clearError(); emit historyChanged(); return true;
}
}
