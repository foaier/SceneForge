#include "aiserviceprofile.h"

#include <QCryptographicHash>
#include <QDate>
#include <QHostAddress>
#include <QJsonDocument>
#include <QUuid>
#include <QUrl>

namespace sceneforge::ai {

bool AiServiceProfile::isValid(QString* errorMessage) const
{
    const auto fail = [errorMessage](const QString& message) {
        if (errorMessage) {
            *errorMessage = message;
        }
        return false;
    };

    if (name.trimmed().isEmpty()) {
        return fail(QStringLiteral("请填写服务名称。"));
    }
    if (!id.isEmpty() && QUuid::fromString(id).isNull()) {
        return fail(QStringLiteral("服务配置身份无效。"));
    }
    if (capability != QStringLiteral("text")
        && capability != QStringLiteral("image")
        && capability != QStringLiteral("video")) {
        return fail(QStringLiteral("服务能力必须是文本、图片或视频。"));
    }
    const QString expectedProtocol = capability == QStringLiteral("video")
                                         ? QStringLiteral("video_unverified")
                                         : QStringLiteral("openai_compatible");
    if (protocol != expectedProtocol) {
        return fail(capability == QStringLiteral("video")
                        ? QStringLiteral("视频服务协议尚未选定或核验。")
                        : QStringLiteral("当前文本/图片服务仅支持 OpenAI 兼容协议配置。"));
    }
    if (model.trimmed().isEmpty()) {
        return fail(QStringLiteral("请填写模型标识。"));
    }

    const QUrl url(endpoint.trimmed());
    if (!url.isValid() || url.host().isEmpty() || !url.userName().isEmpty()
        || !url.password().isEmpty() || !url.query().isEmpty()
        || !url.fragment().isEmpty()) {
        return fail(QStringLiteral("服务地址无效，且不能在地址中包含凭据或查询参数。"));
    }
    if (url.scheme() != QStringLiteral("https")
        && !(url.scheme() == QStringLiteral("http") && usesLoopbackEndpoint())) {
        return fail(QStringLiteral("外部服务必须使用 HTTPS；HTTP 仅允许本机回环地址。"));
    }
    const QStringList fields{"retention", "training", "cost", "quota", "limits", "rights", "deletionChannel", "deletionLimits", "sourceUrl", "reviewedAt", "reviewAfter"};
    for (auto it = disclosure.begin(); it != disclosure.end(); ++it) {
        if (!fields.contains(it.key()) || it.value().metaType().id() != QMetaType::QString || it.value().toString().size() > 8000)
            return fail(QStringLiteral("服务资料字段无效或超过 8000 字符。"));
    }
    const auto reviewed = disclosure.value("reviewedAt").toString(), expires = disclosure.value("reviewAfter").toString();
    for (const auto& date : {reviewed, expires})
        if (!date.isEmpty() && (date.size() != 10 || !QDate::fromString(date, Qt::ISODate).isValid()))
            return fail(QStringLiteral("资料日期须为 YYYY-MM-DD，未知时留空。"));
    if ((!reviewed.isEmpty() && !expires.isEmpty() && reviewed > expires)
        || QDate::fromString(reviewed, Qt::ISODate) > QDate::currentDate())
        return fail(QStringLiteral("资料核对日期或复核期限无效。"));
    const QUrl source(disclosure.value("sourceUrl").toString());
    if (!source.isEmpty() && (!source.isValid() || source.host().isEmpty()
        || !QStringList{"https", "http"}.contains(source.scheme()) || !source.userInfo().isEmpty()))
        return fail(QStringLiteral("服务资料来源须为不含凭据的 HTTP(S) 链接。"));
    return true;
}

bool AiServiceProfile::usesLoopbackEndpoint() const
{
    const QUrl url(endpoint.trimmed());
    const QString host = url.host().toLower();
    if (host == QStringLiteral("localhost")) {
        return true;
    }

    QHostAddress address;
    return address.setAddress(host) && address.isLoopback();
}

QString AiServiceProfile::authorizationFingerprint() const
{
    const QByteArray identity = (protocol + QLatin1Char('\n') + capability
                                 + QLatin1Char('\n') + endpoint + QLatin1Char('\n')
                                 + model + QLatin1Char('\n') + dataHandlingNote).toUtf8()
        + QJsonDocument::fromVariant(disclosure).toJson(QJsonDocument::Compact) + disclosureState().toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(identity,
                                                         QCryptographicHash::Sha256).toHex());
}

QString AiServiceProfile::disclosureState() const
{
    const auto expires = QDate::fromString(disclosure.value("reviewAfter").toString(), Qt::ISODate);
    if (expires.isValid() && expires < QDate::currentDate()) return "expired";
    if (disclosure.value("sourceUrl").toString().isEmpty()
        || !QDate::fromString(disclosure.value("reviewedAt").toString(), Qt::ISODate).isValid() || !expires.isValid()) return "unknown";
    return "user_recorded";
}

QString AiServiceProfile::disclosureSummary() const
{
    const auto state = disclosureState();
    QStringList lines{state == "expired" ? QStringLiteral("服务资料已过期，以下旧记录需重新核实。")
        : state == "unknown" ? QStringLiteral("服务资料来源或有效期不完整，状态待确认。")
        : QStringLiteral("以下为用户登记的服务资料，未经本产品独立验证。")};
    const QList<QPair<QString, QString>> fields{{"retention", "输入保存期限"}, {"training", "模型训练用途"},
        {"cost", "费用"}, {"quota", "额度"}, {"limits", "生成限制"}, {"rights", "商业使用与权利条款"},
        {"deletionChannel", "服务端删除渠道"}, {"deletionLimits", "删除限制"}, {"sourceUrl", "资料来源"},
        {"reviewedAt", "资料核对日期"}, {"reviewAfter", "下次复核日期"}};
    for (const auto& field : fields) {
        const auto value = disclosure.value(field.first).toString().trimmed();
        lines.append(field.second + QStringLiteral("：") + (value.isEmpty() ? QStringLiteral("未知") : value));
    }
    lines.append(QStringLiteral("补充说明：") + dataHandlingNote);
    lines.append(QStringLiteral("撤销授权、清理本地记录或删除作品不会自动删除服务端副本；费用与权利信息不构成免费、保密或可商用保证。"));
    return lines.join('\n');
}

QVariantMap AiServiceProfile::toVariantMap(bool hasCredential) const
{
    return {
        {QStringLiteral("id"), id},
        {QStringLiteral("name"), name},
        {QStringLiteral("capability"), capability},
        {QStringLiteral("protocol"), protocol},
        {QStringLiteral("endpoint"), endpoint},
        {QStringLiteral("model"), model},
        {QStringLiteral("dataHandlingNote"), dataHandlingNote},
        {QStringLiteral("disclosure"), disclosure},
        {QStringLiteral("disclosureState"), disclosureState()},
        {QStringLiteral("dataHandlingSummary"), disclosureSummary()},
        {QStringLiteral("networkScope"), usesLoopbackEndpoint()
             ? QStringLiteral("local") : QStringLiteral("external")},
        {QStringLiteral("hasCredential"), hasCredential}
    };
}

AiServiceProfile AiServiceProfile::fromVariantMap(const QVariantMap& values)
{
    AiServiceProfile profile;
    profile.id = values.value(QStringLiteral("id")).toString().trimmed();
    profile.name = values.value(QStringLiteral("name")).toString().trimmed();
    profile.capability = values.value(QStringLiteral("capability")).toString().trimmed();
    profile.protocol = values.value(QStringLiteral("protocol"),
                                    QStringLiteral("openai_compatible")).toString().trimmed();
    profile.endpoint = values.value(QStringLiteral("endpoint")).toString().trimmed();
    profile.model = values.value(QStringLiteral("model")).toString().trimmed();
    profile.dataHandlingNote = values.value(QStringLiteral("dataHandlingNote")).toString().trimmed();
    profile.disclosure = values.value(QStringLiteral("disclosure")).toMap();
    if (profile.dataHandlingNote.isEmpty()) {
        profile.dataHandlingNote = QStringLiteral("服务的数据保留和训练方式未知。");
    }
    return profile;
}

} // namespace sceneforge::ai
