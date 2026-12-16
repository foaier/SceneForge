#include "trustcatalog.h"
#include <QJsonDocument>
#include <QSet>
#include <functional>

namespace sceneforge::project {
QVariantMap defaultTrustRights()
{
    return {{"owner", ""}, {"acquiredFrom", ""}, {"licenseType", ""}, {"restrictions", ""},
        {"regions", ""}, {"validUntil", ""}, {"attribution", ""}, {"commercialUse", "unknown"},
        {"status", "pending"}, {"evidenceNote", ""}, {"notes", ""}, {"origin", "unknown"},
        {"service", ""}, {"generatedAt", ""}, {"sourceKeys", QStringList{}}};
}
namespace {
QStringList sourcesFor(const QString& key, const QVariantMap& catalog, const QVariantMap& records)
{
    auto sources = catalog.value(key).toMap().value("sourceKeys").toStringList();
    for (const auto& source : records.value(key).toMap().value("data").toMap().value("sourceKeys").toStringList())
        if (!sources.contains(source)) sources.append(source);
    return sources;
}
}
bool validateTrustRights(const QVariantMap& values, const QString& key, const QVariantMap& catalog,
    const QVariantMap& records, QString* error)
{
    if (error) error->clear();
    const auto fail = [&](const QString& message) { if (error) *error = message; return false; };
    const auto defaults = defaultTrustRights();
    if (!catalog.contains(key) || values.size() != defaults.size()
        || QJsonDocument::fromVariant(values).toJson().size() > 128 * 1024)
        return fail(QStringLiteral("权利对象、字段或记录大小无效。"));
    for (auto it = values.begin(); it != values.end(); ++it) {
        if (!defaults.contains(it.key())) return fail(QStringLiteral("权利记录含有未知字段。"));
        if (it.key() != "sourceKeys" && (it.value().metaType().id() != QMetaType::QString || it.value().toString().size() > 8000))
            return fail(QStringLiteral("权利字段须为 8000 字符以内的文字。"));
    }
    if (!QStringList{"confirmed", "restricted", "pending", "expired", "unusable"}.contains(values.value("status").toString())
        || !QStringList{"allowed", "restricted", "prohibited", "unknown"}.contains(values.value("commercialUse").toString())
        || !QStringList{"ai_generated", "ai_assisted", "human", "unknown"}.contains(values.value("origin").toString()))
        return fail(QStringLiteral("授权、商业使用或创作来源状态无效。"));
    const auto expiry = values.value("validUntil").toString();
    if (!expiry.isEmpty() && (!QDate::fromString(expiry, Qt::ISODate).isValid() || expiry.size() != 10))
        return fail(QStringLiteral("有效期须为 YYYY-MM-DD；未知时留空。"));
    const auto generated = values.value("generatedAt").toString();
    if (!generated.isEmpty() && !QDateTime::fromString(generated, Qt::ISODate).isValid())
        return fail(QStringLiteral("生成时间须为 ISO 日期时间；未知时留空。"));
    if (values.value("status") == "confirmed" && (values.value("owner").toString().trimmed().isEmpty()
        || values.value("evidenceNote").toString().trimmed().isEmpty()))
        return fail(QStringLiteral("用户确认授权时须填写所有者和权利证明说明；这仍属于用户声明。"));
    if (values.value("sourceKeys").metaType().id() != QMetaType::QStringList
        && values.value("sourceKeys").metaType().id() != QMetaType::QVariantList)
        return fail(QStringLiteral("来源关联格式无效。"));
    const auto sources = values.value("sourceKeys").toStringList();
    if (values.value("sourceKeys").metaType().id() == QMetaType::QVariantList) {
        const auto rawSources = values.value("sourceKeys").toList();
        for (const auto& source : rawSources)
            if (source.metaType().id() != QMetaType::QString) return fail(QStringLiteral("来源关联必须使用文字身份。"));
    }
    if (sources.size() > 256) return fail(QStringLiteral("单项来源关联不能超过 256 项。"));
    QSet<QString> unique;
    for (const auto& source : sources) {
        if (!catalog.contains(source) || unique.contains(source)) return fail(QStringLiteral("来源不存在或重复，请重新选择。"));
        unique.insert(source);
        QSet<QString> visited; QStringList pending{source};
        while (!pending.isEmpty()) {
            const auto current = pending.takeLast();
            if (current == key) return fail(QStringLiteral("来源关联会形成循环，未保存。"));
            if (visited.contains(current)) continue;
            visited.insert(current); pending.append(sourcesFor(current, catalog, records));
        }
    }
    return true;
}

QVariantMap assessTrustAsset(const QString& key, const QVariantMap& catalog, const QVariantMap& records, const QDate& today)
{
    if (!catalog.contains(key)) return {};
    QVariantList ancestors, warnings; QVariantMap basis; QSet<QString> visited;
    QStringList pending{key};
    while (!pending.isEmpty()) {
        const auto current = pending.takeFirst();
        if (visited.contains(current)) continue;
        visited.insert(current);
        const auto item = catalog.value(current).toMap();
        const auto record = records.value(current).toMap();
        const auto values = record.value("data", defaultTrustRights()).toMap();
        QString status = values.value("status", "pending").toString();
        const auto until = QDate::fromString(values.value("validUntil").toString(), Qt::ISODate);
        if (status != "unusable" && until.isValid() && until < today) status = "expired";
        QVariantMap row{{"key", current}, {"title", item.value("title", current)}, {"status", status},
            {"userDeclaration", values}, {"systemObserved", item.value("observed")}, {"recordId", record.value("recordId")},
            {"informationType", "user_declaration_not_verified"}};
        if (current != key) ancestors.append(row);
        if (status != "confirmed") warnings.append(row);
        const auto observation = item.value("observed").toMap();
        const auto voice = observation.value("authorization").toMap();
        for (const auto& value : observation.value("voiceWarnings").toList()) {
            auto warning = row; const auto voiceWarning = value.toMap(); warning.insert("status", voiceWarning.value("status"));
            warning.insert("message", voiceWarning.value("message")); warning.insert("informationType", "recorded_voice_authorization"); warnings.append(warning);
        }
        if (!voice.isEmpty() && !voice.value("allowed").toBool()) {
            auto warning = row; warning.insert("status", voice.value("status"));
            warning.insert("message", voice.value("message")); warning.insert("informationType", "recorded_voice_authorization");
            warnings.append(warning);
        }
        const auto origin = observation.value("origin").toString();
        if ((origin == "ai_generated" || origin == "ai_assisted")
            && observation.value("generation").toMap().value("serviceRights").toString().trimmed().isEmpty()) {
            auto warning = row; warning.insert("status", "pending");
            warning.insert("message", QStringLiteral("生成服务的权利条款未知，不能推定为可商用、排他或全球发布授权。"));
            warning.insert("informationType", "unknown_service_rights"); warnings.append(warning);
        }
        basis.insert(current, QVariantMap{{"record", record}, {"observed", item.value("observed")}, {"status", status}});
        pending.append(sourcesFor(current, catalog, records));
    }
    // 反向遍历衍生及引用关系，列出全部已知受影响位置，而非只列第一处使用。
    QSet<QString> affected{key}; QVariantList locations;
    bool added = true;
    while (added) {
        added = false;
        for (auto it = catalog.begin(); it != catalog.end(); ++it) {
            if (affected.contains(it.key())) continue;
            for (const auto& source : sourcesFor(it.key(), catalog, records)) if (affected.contains(source)) {
                affected.insert(it.key()); locations.append(it.value()); added = true; break;
            }
        }
    }
    auto result = catalog.value(key).toMap();
    result.insert("userDeclaration", records.value(key).toMap().value("data", defaultTrustRights()));
    result.insert("recordId", records.value(key).toMap().value("recordId"));
    result.insert("sourceAssets", ancestors); result.insert("affectedLocations", locations);
    result.insert("rightsWarnings", warnings); result.insert("basisDigest", trustDigest(basis));
    result.insert("informationNotice", QStringLiteral("授权资料来自用户声明；系统观察只表示已记录的内容与关联，不验证商业、排他或全球发布权。"));
    return result;
}
}
