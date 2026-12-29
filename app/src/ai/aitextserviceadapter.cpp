#include "aitextserviceadapter.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QScopeGuard>
#include <QUuid>

namespace sceneforge::ai {
namespace {
constexpr qint64 maximumResponseBytes = 16 * 1024 * 1024;
constexpr qint64 networkReadBufferBytes = 64 * 1024;
}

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
    m_requestSecrets.insert(taskId, secret);
    reply->setReadBufferSize(networkReadBufferBytes);
    connect(reply, &QIODevice::readyRead, this, [this, taskId, reply] {
        if (!readResponse(taskId, reply)) {
            m_oversizedTasks.insert(taskId);
            reply->abort();
        }
    });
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

bool AiTextServiceAdapter::readResponse(const QString& taskId, QNetworkReply* reply)
{
    QByteArray& buffered = m_responseBuffers[taskId];
    if (buffered.size() > maximumResponseBytes) return false;
    if (reply->isOpen() && reply->bytesAvailable() > 0) {
        // 多读一个字节用于识别越界；即使服务不提供 Content-Length 也限制实际响应。
        buffered.append(reply->read(qMin(reply->bytesAvailable(), maximumResponseBytes - buffered.size() + 1)));
    }
    return buffered.size() <= maximumResponseBytes;
}

void AiTextServiceAdapter::finishRequest(const QString& taskId, QNetworkReply* reply)
{
    QNetworkAccessManager* manager = m_managers.take(taskId);
    m_replies.remove(taskId);
    const bool cancelled = m_cancelledTasks.remove(taskId) > 0;
    bool oversized = m_oversizedTasks.remove(taskId) > 0;
    if (!cancelled && !oversized) oversized = !readResponse(taskId, reply);
    const QByteArray responseBody = m_responseBuffers.take(taskId);
    QString secret = m_requestSecrets.take(taskId);
    const auto clearSecret = qScopeGuard([&secret] { secret.fill(QChar(u'\0')); });
    const auto redact = [&secret](QString message) {
        if (!secret.isEmpty()) message.replace(secret, QStringLiteral("[已隐藏]"));
        return message;
    };
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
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
    if (oversized) {
        emit requestFailed(taskId, QStringLiteral("response_too_large"),
                           QStringLiteral("文本服务响应超过 16 MiB 限制，已停止接收。请缩小生成范围后重试。"));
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
        emit requestFailed(taskId, httpErrorCategory(statusCode, providerCode), redact(message));
        return;
    }
    if (networkError != QNetworkReply::NoError) {
        const QString category = networkError == QNetworkReply::TimeoutError
                                     ? QStringLiteral("timeout")
                                     : QStringLiteral("network_error");
        emit requestFailed(taskId, category, redact(networkErrorText));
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
