#include "trustriskrules.h"
#include "trustcatalog.h"
#include <QJsonDocument>
#include <QSet>

namespace sceneforge::project {
QVariantList defaultTrustRiskRules()
{
    QVariantList result;
    const auto add = [&](const QString& id, const QString& title, const QString& matcher, const QStringList& kinds) {
        result.append(QVariantMap{{"id", id}, {"title", title}, {"matcher", matcher}, {"pattern", ""},
            {"kinds", kinds}, {"enabled", true}, {"source", QStringLiteral("SceneForge 产品检查规则；非平台或法律结论")},
            {"version", "1"}, {"updatedAt", "2026-12-15"}});
    };
    add("rights", QStringLiteral("使用授权待复核"), "rights", {"media", "image", "font", "document", "text", "subtitle"});
    add("origin", QStringLiteral("内容来源未知"), "origin_unknown", {"media", "image", "text", "script_version", "subtitle"});
    add("picture", QStringLiteral("画面需人工检查"), "manual", {"image", "shot"});
    add("sound", QStringLiteral("声音需人工检查"), "manual", {"media", "dialogue"});
    add("voice", QStringLiteral("声音许可发生变化"), "voice", {"voice_authorization"});
    return result;
}

bool validateTrustRiskRules(const QVariantList& rules, QString* error)
{
    if (error) error->clear();
    const auto fail = [&] { if (error) *error = QStringLiteral("风险规则格式无效：最多 100 项，需唯一身份、名称、依据、版本、日期和检查范围；关键词不能为空。"); return false; };
    if (rules.size() > 100 || QJsonDocument::fromVariant(rules).toJson().size() > 128 * 1024) return fail();
    const QStringList fields{"id", "title", "matcher", "pattern", "kinds", "enabled", "source", "version", "updatedAt"};
    const QStringList kinds{"project", "episode", "shot", "sequence", "media", "image", "font", "text", "script_version", "document", "dialogue", "subtitle", "voice_authorization"};
    QSet<QString> ids;
    for (const auto& value : rules) {
        if (value.metaType().id() != QMetaType::QVariantMap) return fail();
        const auto rule = value.toMap();
        if (rule.size() != fields.size() || rule.value("enabled").metaType().id() != QMetaType::Bool) return fail();
        for (const auto& field : fields) {
            if (!rule.contains(field)) return fail();
            if (field == "enabled" || field == "kinds") continue;
            if (rule.value(field).metaType().id() != QMetaType::QString || rule.value(field).toString().size() > 2000
                || (field != "pattern" && rule.value(field).toString().trimmed().isEmpty())) return fail();
        }
        const auto id = rule.value("id").toString();
        if (id.size() > 100 || ids.contains(id)) return fail();
        ids.insert(id);
        const auto matcher = rule.value("matcher").toString();
        if (!QStringList{"contains", "rights", "origin_unknown", "manual", "voice"}.contains(matcher)
            || (matcher == "contains" && rule.value("pattern").toString().trimmed().isEmpty())) return fail();
        const auto date = rule.value("updatedAt").toString();
        if (date.size() != 10 || !QDate::fromString(date, Qt::ISODate).isValid()) return fail();
        const auto scope = rule.value("kinds");
        if (scope.metaType().id() != QMetaType::QStringList && scope.metaType().id() != QMetaType::QVariantList) return fail();
        if (scope.toStringList().isEmpty()) return fail();
        QSet<QString> unique;
        for (const auto& kind : scope.toStringList()) {
            if (!kinds.contains(kind) || unique.contains(kind)) return fail();
            unique.insert(kind);
        }
    }
    return true;
}

QVariantList evaluateTrustRisks(const QVariantMap& catalog, const QVariantMap& rights, const QVariantList& rules)
{
    QVariantList findings;
    for (const auto& value : rules) {
        const auto rule = value.toMap();
        if (!rule.value("enabled").toBool()) continue;
        for (auto it = catalog.begin(); it != catalog.end(); ++it) {
            const auto item = it.value().toMap();
            if (!rule.value("kinds").toStringList().contains(item.value("kind").toString())) continue;
            const auto observed = item.value("observed").toMap();
            const auto declaration = rights.value(it.key()).toMap().value("data", defaultTrustRights()).toMap();
            const auto matcher = rule.value("matcher").toString();
            QString evidence, classification = "rule_match";
            if (matcher == "contains") {
                // 只匹配已有文字/描述，不冒称识别了像素或声波内容。
                const QString text = item.value("title").toString() + "\n" + observed.value("text").toString()
                    + "\n" + observed.value("description").toString();
                const auto index = text.indexOf(rule.value("pattern").toString(), 0, Qt::CaseInsensitive);
                if (index < 0) continue;
                evidence = QStringLiteral("文字规则匹配：") + text.mid(std::max(0, int(index) - 40), 160);
            } else if (matcher == "rights") {
                auto state = declaration.value("status", "pending").toString();
                const auto expiry = QDate::fromString(declaration.value("validUntil").toString(), Qt::ISODate);
                if (expiry.isValid() && expiry < QDate::currentDate() && state != "unusable") state = "expired";
                if (state == "confirmed" && declaration.value("commercialUse") == "allowed") continue;
                evidence = QStringLiteral("本地授权记录：%1；商业用途：%2。用户声明未经系统验证。")
                    .arg(state, declaration.value("commercialUse", "unknown").toString());
                classification = "recorded_fact";
            } else if (matcher == "origin_unknown") {
                if (declaration.value("origin", "unknown") != "unknown" || observed.value("origin", "unknown") != "unknown") continue;
                evidence = QStringLiteral("未记录可识别的创作来源；不能据此判定为人工或 AI 生成。");
                classification = "uncertain";
            } else if (matcher == "voice") {
                const auto assessment = observed.value("authorization").toMap();
                if (assessment.value("allowed").toBool()) continue;
                evidence = assessment.value("message").toString(); classification = "recorded_fact";
            } else {
                evidence = QStringLiteral("需要播放或查看原内容；当前规则未执行模型判断，也未验证画面、声音或法律风险。");
                classification = "uncertain";
            }
            QVariantMap finding{{"key", it.key()}, {"title", item.value("title")}, {"kind", item.value("kind")},
                {"rule", rule}, {"classification", classification}, {"evidence", evidence},
                {"impact", item.value("locations")}, {"status", "open"}, {"reason", ""}, {"blocking", false},
                {"options", QStringList{"revise", "ignored", "addressed", "recheck"}}};
            finding.insert("id", trustDigest(finding)); findings.append(finding);
        }
    }
    return findings;
}
}
