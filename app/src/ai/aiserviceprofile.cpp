#include "aiserviceprofile.h"

#include <QCryptographicHash>
#include <QHostAddress>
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
                                 + model + QLatin1Char('\n') + dataHandlingNote).toUtf8();
    return QString::fromLatin1(QCryptographicHash::hash(identity,
                                                         QCryptographicHash::Sha256).toHex());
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
    if (profile.dataHandlingNote.isEmpty()) {
        profile.dataHandlingNote = QStringLiteral("服务的数据保留和训练方式未知。");
    }
    return profile;
}

} // namespace sceneforge::ai
