#include "aitextserviceadapter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUuid>

namespace sceneforge::ai {

AiTextServiceAdapter::AiTextServiceAdapter(QObject* parent)
    : QObject(parent)
{
}

QString AiTextServiceAdapter::submit(const AiServiceProfile& profile,
                                     const QString& secret,
                                     const QString& systemInstruction,
                                     const QString& userContent,
                                     bool requireJsonObject,
                                     int candidateCount,
                                     QString* errorMessage)
{
    QString validationError;
    if (!profile.isValid(&validationError)
        || profile.capability != QStringLiteral("text")) {
        if (errorMessage) {
            *errorMessage = validationError.isEmpty()
                                ? QStringLiteral("所选服务不支持文本生成。")
                                : validationError;
        }
        return {};
    }
    if (secret.trimmed().isEmpty() || userContent.trimmed().isEmpty()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("服务凭据或待处理内容为空。 ");
        }
        return {};
    }
    if (candidateCount != 1 && candidateCount != 3) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("文本生成候选数量只支持 1 或 3。 ");
        }
        return {};
    }

    const QUrl url = completionUrl(profile.endpoint);
    if (!url.isValid()) {
        if (errorMessage) {
            *errorMessage = QStringLiteral("服务地址无法构造成文本生成接口。 ");
        }
        return {};
    }

    QJsonArray messages;
    if (!systemInstruction.trimmed().isEmpty()) {
        messages.append(QJsonObject{
            {QStringLiteral("role"), QStringLiteral("system")},
            {QStringLiteral("content"), systemInstruction}
        });
    }
    messages.append(QJsonObject{
        {QStringLiteral("role"), QStringLiteral("user")},
        {QStringLiteral("content"), userContent}
    });

    QJsonObject payload{
        {QStringLiteral("model"), profile.model},
        {QStringLiteral("messages"), messages}
    };
    if (candidateCount > 1) {
        payload.insert(QStringLiteral("n"), candidateCount);
    }
    if (requireJsonObject) {
        payload.insert(QStringLiteral("response_format"), QJsonObject{
            {QStringLiteral("type"), QStringLiteral("json_object")}
        });
    }

    QNetworkRequest request(url);
    request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
    request.setRawHeader("Authorization", "Bearer " + secret.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(90000);

    auto* manager = new QNetworkAccessManager(this);
    if (profile.usesLoopbackEndpoint()) {
        manager->setProxy(QNetworkProxy::NoProxy);
    }

    const QString taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    QNetworkReply* reply = manager->post(
        request, QJsonDocument(payload).toJson(QJsonDocument::Compact));
    m_managers.insert(taskId, manager);
    m_replies.insert(taskId, reply);
    connect(reply, &QNetworkReply::finished, this, [this, taskId, reply] {
        finishRequest(taskId, reply);
    });
    return taskId;
}

bool AiTextServiceAdapter::cancel(const QString& taskId)
{
    const auto reply = m_replies.constFind(taskId);
    if (reply == m_replies.cend()) {
        return false;
    }
    m_cancelledTasks.insert(taskId);
    reply.value()->abort();
    return true;
}

void AiTextServiceAdapter::finishRequest(const QString& taskId, QNetworkReply* reply)
{
    QNetworkAccessManager* manager = m_managers.take(taskId);
    m_replies.remove(taskId);
    const bool cancelled = m_cancelledTasks.remove(taskId) > 0;
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray responseBody = reply->readAll();
    const QNetworkReply::NetworkError networkError = reply->error();
    const QString networkErrorText = reply->errorString();
    reply->deleteLater();
    if (manager) {
        manager->deleteLater();
    }

    if (cancelled) {
        emit requestFailed(taskId, QStringLiteral("cancelled"),
                           QStringLiteral("请求已取消；服务端是否已收到内容无法确认。"));
        return;
    }

    const QJsonDocument document = QJsonDocument::fromJson(responseBody);
    const QJsonObject root = document.object();
    if (statusCode != 0 && (statusCode < 200 || statusCode >= 300)) {
        const QJsonObject providerError = root.value(QStringLiteral("error")).toObject();
        const QString providerCode = providerError.value(QStringLiteral("code")).toString();
        QString message = providerError.value(QStringLiteral("message")).toString();
        if (message.isEmpty()) {
            message = QStringLiteral("服务返回 HTTP %1。").arg(statusCode);
        }
        emit requestFailed(taskId, httpErrorCategory(statusCode, providerCode), message);
        return;
    }
    if (networkError != QNetworkReply::NoError) {
        const QString category = networkError == QNetworkReply::TimeoutError
                                     ? QStringLiteral("timeout")
                                     : QStringLiteral("network_error");
        emit requestFailed(taskId, category, networkErrorText);
        return;
    }
    if (document.isNull()) {
        emit requestFailed(taskId, QStringLiteral("malformed_response"),
                           QStringLiteral("服务返回的内容不是有效 JSON。"));
        return;
    }

    const QJsonArray choices = root.value(QStringLiteral("choices")).toArray();
    QStringList candidates;
    for (const QJsonValue& choiceValue : choices) {
        const QString content = choiceValue.toObject()
                                    .value(QStringLiteral("message")).toObject()
                                    .value(QStringLiteral("content")).toString();
        if (!content.trimmed().isEmpty()) {
            candidates.append(content);
        }
    }
    if (candidates.isEmpty()) {
        emit requestFailed(taskId, QStringLiteral("malformed_response"),
                           QStringLiteral("服务响应缺少文本候选内容。"));
        return;
    }
    const QVariantMap usage = root.value(QStringLiteral("usage")).toObject().toVariantMap();
    emit candidatesReady(taskId, candidates, usage);
    emit completionReady(taskId, candidates.first(), usage);
}

QUrl AiTextServiceAdapter::completionUrl(const QString& endpoint)
{
    QUrl url(endpoint.trimmed());
    QString path = url.path();
    while (path.endsWith(QLatin1Char('/'))) {
        path.chop(1);
    }
    if (!path.endsWith(QStringLiteral("/chat/completions"))) {
        path += QStringLiteral("/chat/completions");
    }
    url.setPath(path);
    return url;
}

QString AiTextServiceAdapter::httpErrorCategory(int statusCode,
                                               const QString& providerCode)
{
    if (statusCode == 401 || statusCode == 403) {
        return QStringLiteral("authentication_error");
    }
    if (statusCode == 402) {
        return QStringLiteral("quota_exceeded");
    }
    if (statusCode == 429) {
        return QStringLiteral("rate_limited");
    }
    if (statusCode == 400
        && providerCode.contains(QStringLiteral("content_policy"), Qt::CaseInsensitive)) {
        return QStringLiteral("content_policy");
    }
    if (statusCode == 400 || statusCode == 422) {
        return QStringLiteral("invalid_input");
    }
    if (statusCode >= 500) {
        return QStringLiteral("service_error");
    }
    return QStringLiteral("response_error");
}

} // namespace sceneforge::ai
