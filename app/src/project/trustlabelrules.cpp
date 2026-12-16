#include "trustlabelrules.h"
#include "trustcatalog.h"
#include <QDate>
#include <QJsonDocument>

namespace sceneforge::project {
QVariantMap assessTrustLabels(const QVariantMap& target, const QVariantMap& rightsAssessment, const QVariantMap& credentials)
{
    const auto region = target.value("region").toString();
    const bool china = region.contains(QStringLiteral("中国")) || region.compare("CN", Qt::CaseInsensitive) == 0;
    bool knownAi = false, unknown = false;
    QVariantList sources, credentialLosses;
    auto assets = rightsAssessment.value("sourceAssets").toList();
    assets.append(QVariantMap{{"key", rightsAssessment.value("key")}, {"title", rightsAssessment.value("title")},
        {"userDeclaration", rightsAssessment.value("userDeclaration")}, {"systemObserved", rightsAssessment.value("observed")}});
    for (const auto& value : assets) {
        const auto asset = value.toMap(), declared = asset.value("userDeclaration").toMap(), observed = asset.value("systemObserved").toMap();
        const auto userOrigin = declared.value("origin", "unknown").toString();
        const auto observedOrigin = observed.value("origin", "unknown").toString();
        knownAi |= userOrigin == "ai_generated" || userOrigin == "ai_assisted" || observedOrigin == "ai_generated" || observedOrigin == "ai_assisted";
        unknown |= userOrigin == "unknown" && observedOrigin == "unknown";
        sources.append(QVariantMap{{"key", asset.value("key")}, {"sha256", observed.value("sha256")},
            {"userDeclaredOrigin", userOrigin}, {"observedOrigin", observedOrigin},
            {"service", observed.value("service", declared.value("service", "unknown"))},
            {"generatedAt", observed.value("generatedAt", declared.value("generatedAt", "unknown"))}});
        const auto credential = credentials.value(asset.value("key").toString()).toMap().value("data").toMap();
        if (credential.value("state") == "recognized") credentialLosses.append(QVariantMap{
            {"key", asset.value("key")}, {"title", asset.value("title")}, {"sourceSha256", credential.value("sourceSha256")},
            {"state", "lost_on_reencode"}, {"message", QStringLiteral("重新编码成片不保留此素材的 C2PA 签名凭证。原文件仍保留；导出后需单独检查。")}});
    }
    const bool mandatoryFile = target.value("requiredFileLabel").toBool();
    const bool mandatoryVisible = target.value("requiredVisibleLabel").toBool();
    const bool file = mandatoryFile || target.value("includeFileLabel").toBool();
    const bool visible = mandatoryVisible || target.value("includeVisibleLabel").toBool();
    QVariantList rules;
    rules.append(QVariantMap{{"id", "cac-2025-label-measures"}, {"version", "2025-09-01"},
        {"source", "https://www.cac.gov.cn/2025-03/14/c_1743654684782215.htm"}, {"reviewedAt", "2026-12-15"}, {"reviewAfter", "2027-03-15"},
        {"status", china ? "undetermined" : "outside_selected_region"},
        {"reason", china ? QStringLiteral("第 2、4、5、10、11 条：部分义务取决于网络信息服务、委托和发布关系，产品无法判定这些事实。文件内字段还须核对适用强制标准；本产品自定义来源字段不等于国标标识。无需自我认定法律身份。")
            : QStringLiteral("仅报告当前所选地区；没有对其他地区适用性作出结论。")}});
    if (mandatoryFile || mandatoryVisible) rules.append(QVariantMap{{"id", "user-delivery-requirement"}, {"version", "1"},
        {"source", target.value("labelRequirementSource")}, {"status", "applicable"},
        {"reason", QStringLiteral("用户登记的本次交付约定：必需项由导出器强制补充；不是对法律适用身份的认定。")},
        {"requiredFileLabel", mandatoryFile}, {"requiredVisibleLabel", mandatoryVisible}});
    const QVariantMap metadata{{"format", "sceneforge.provenance.v1"}, {"versionKey", rightsAssessment.value("key")},
        {"classification", knownAi ? "contains_ai_generated_or_assisted" : unknown ? "origin_not_fully_known" : "user_declared_human"},
        {"sources", sources}, {"target", QVariantMap{{"region", region}, {"platform", target.value("platform")}, {"contentType", target.value("contentType")}}},
        {"notice", "User declarations and system observations are distinct. Not a C2PA credential or a legal compliance certification."}};
    const auto metadataJson = QString::fromUtf8(QJsonDocument::fromVariant(metadata).toJson(QJsonDocument::Compact));
    const bool missingBasis = (mandatoryFile || mandatoryVisible) && target.value("labelRequirementSource").toString().trimmed().isEmpty();
    const bool tooLarge = file && metadataJson.toUtf8().size() > 65536;
    return {{"status", "undetermined"}, {"rules", rules}, {"knownAi", knownAi}, {"unknownOrigin", unknown},
        {"requiredFileLabel", mandatoryFile}, {"requiredVisibleLabel", mandatoryVisible},
        {"visibleStatus", visible ? "will_add" : "optional_omitted"}, {"fileStatus", file ? "will_write_and_read_back" : "optional_omitted"},
        {"credentialStatus", credentialLosses.isEmpty() ? "not_established_for_output" : "source_credentials_will_be_lost"},
        {"credentialLosses", credentialLosses}, {"fileMetadata", file ? metadataJson : QString{}},
        {"visibleText", visible ? (knownAi ? QStringLiteral("含 AI 生成 / 辅助内容") : QStringLiteral("创作来源：用户声明 / 待核实")) : QString{}},
        {"position", target.value("labelPosition", "top")}, {"blocked", missingBasis || tooLarge},
        {"message", missingBasis ? QStringLiteral("请填写必需标识的交付约定来源。") : tooLarge ? QStringLiteral("文件内来源清单超过 64 KiB，不能完整写入；请缩小交付内容范围。")
            : QStringLiteral("适用法律或平台要求仍待核实。可见提示、文件内自定义来源标识和 C2PA 凭证分别报告；本次检查只覆盖所选地区、平台和版本，不保证满足全部发布规定。")}};
}
}
