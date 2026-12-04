#include "aiimageserviceadapter.h"

#include <QHttpMultiPart>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QUrl>
#include <QUuid>
#include <cmath>

namespace sceneforge::ai {
namespace {

constexpr qsizetype maximumImageBytes = 32 * 1024 * 1024;
constexpr qsizetype maximumResponseBytes = 80 * 1024 * 1024;
constexpr qsizetype maximumReferenceBytes = 20 * 1024 * 1024;

QString contentTypeFor(const QByteArray& image)
{
    if (image.startsWith("\x89PNG\r\n\x1a\n")) return QStringLiteral("image/png");
    if (image.startsWith("\xff\xd8\xff")) return QStringLiteral("image/jpeg");
    return {};
}

QString httpErrorCategory(int statusCode, const QString& providerCode)
{
    if (statusCode == 401 || statusCode == 403) return QStringLiteral("authorization");
    if (statusCode == 408 || statusCode == 429) return QStringLiteral("rate_limited");
    if (statusCode >= 500) return QStringLiteral("service_error");
    if (providerCode.contains(QStringLiteral("content"), Qt::CaseInsensitive)
        || providerCode.contains(QStringLiteral("safety"), Qt::CaseInsensitive)) {
        return QStringLiteral("content_rejected");
    }
    if (statusCode >= 400) return QStringLiteral("invalid_request");
    return QStringLiteral("network_error");
}

QHttpPart textPart(const QString& name, const QString& value)
{
    QHttpPart part;
    part.setHeader(QNetworkRequest::ContentDispositionHeader,
                   QStringLiteral("form-data; name=\"%1\"").arg(name));
    part.setBody(value.toUtf8());
    return part;
}

} // namespace

AiImageServiceAdapter::AiImageServiceAdapter(QObject* parent)
    : QObject(parent)
{
}

QString AiImageServiceAdapter::submit(const AiServiceProfile& profile,
                                     const QString& secret,
                                     const QString& prompt,
                                     const QString& size,
                                     int candidateCount,
                                     const QList<QByteArray>& referenceImages,
                                     QString* errorMessage)
{
    QString validationError;
    if (!profile.isValid(&validationError) || profile.capability != QStringLiteral("image")) {
        if (errorMessage) *errorMessage = validationError.isEmpty()
            ? QStringLiteral("所选服务不支持图片生成。") : validationError;
        return {};
    }
    static const QStringList supportedSizes{
        QStringLiteral("1024x1024"), QStringLiteral("1024x1536"), QStringLiteral("1536x1024")};
    if (secret.trimmed().isEmpty() || prompt.trimmed().isEmpty() || prompt.size() > 4000
        || (candidateCount < 1 || candidateCount > 4) || !supportedSizes.contains(size)) {
        if (errorMessage) *errorMessage = QStringLiteral("凭据、提示词、画幅或候选数量无效。 ");
        return {};
    }
    qsizetype referenceBytes = 0;
    for (const QByteArray& image : referenceImages) {
        referenceBytes += image.size();
        if (image.size() <= 0 || image.size() > maximumImageBytes || contentTypeFor(image).isEmpty()
            || referenceBytes > maximumReferenceBytes) {
            if (errorMessage) *errorMessage = QStringLiteral("参考图片必须是 PNG/JPEG，单张不超过 32 MiB，总量不超过 20 MiB。 ");
            return {};
        }
    }
    if (!referenceImages.isEmpty() && candidateCount > 1) {
        if (errorMessage) *errorMessage = QStringLiteral("带参考图片的生成暂限制为 1 个候选；可再次提交不同方案。 ");
        return {};
    }

    const bool edit = !referenceImages.isEmpty();
    const QUrl url = imageUrl(profile.endpoint, edit);
    if (!url.isValid()) {
        if (errorMessage) *errorMessage = QStringLiteral("服务地址无法构造成 OpenAI 兼容图片接口。 ");
        return {};
    }
    auto* manager = new QNetworkAccessManager(this);
    if (profile.usesLoopbackEndpoint()) manager->setProxy(QNetworkProxy::NoProxy);
    QNetworkRequest request(url);
    request.setRawHeader("Authorization", "Bearer " + secret.toUtf8());
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setTransferTimeout(180000);

    QNetworkReply* reply = nullptr;
    if (!edit) {
        request.setHeader(QNetworkRequest::ContentTypeHeader, QStringLiteral("application/json"));
        const QJsonObject body{
            {QStringLiteral("model"), profile.model},
            {QStringLiteral("prompt"), prompt.trimmed()},
            {QStringLiteral("n"), candidateCount},
            {QStringLiteral("size"), size},
            {QStringLiteral("response_format"), QStringLiteral("b64_json")}
        };
        reply = manager->post(request, QJsonDocument(body).toJson(QJsonDocument::Compact));
    } else {
        auto* multipart = new QHttpMultiPart(QHttpMultiPart::FormDataType, manager);
        multipart->append(textPart(QStringLiteral("model"), profile.model));
        multipart->append(textPart(QStringLiteral("prompt"), prompt.trimmed()));
        multipart->append(textPart(QStringLiteral("n"), QStringLiteral("1")));
        multipart->append(textPart(QStringLiteral("size"), size));
        multipart->append(textPart(QStringLiteral("response_format"), QStringLiteral("b64_json")));
        for (qsizetype index = 0; index < referenceImages.size(); ++index) {
            QHttpPart imagePart;
            const QString extension = contentTypeFor(referenceImages.at(index))
                    == QStringLiteral("image/png") ? QStringLiteral("png") : QStringLiteral("jpg");
            imagePart.setHeader(QNetworkRequest::ContentTypeHeader,
                                contentTypeFor(referenceImages.at(index)));
            imagePart.setHeader(QNetworkRequest::ContentDispositionHeader,
                QStringLiteral("form-data; name=\"image[]\"; filename=\"reference-%1.%2\"")
                    .arg(index + 1).arg(extension));
            imagePart.setBody(referenceImages.at(index));
            multipart->append(imagePart);
        }
        reply = manager->post(request, multipart);
        multipart->setParent(reply);
    }

    const QString taskId = QUuid::createUuid().toString(QUuid::WithoutBraces);
    m_managers.insert(taskId, manager);
    m_replies.insert(taskId, reply);
    m_candidateCounts.insert(taskId, candidateCount);
    connect(reply, &QIODevice::readyRead, this, [this, taskId, reply] {
        QByteArray& buffered = m_responseBuffers[taskId];
        buffered.append(reply->readAll());
        if (buffered.size() > maximumResponseBytes) {
            m_oversizedTasks.insert(taskId);
            reply->abort();
        }
    });
    connect(reply, &QNetworkReply::finished, this, [this, taskId, reply] {
        finishRequest(taskId, reply);
    });
    if (errorMessage) errorMessage->clear();
    return taskId;
}

bool AiImageServiceAdapter::cancel(const QString& taskId)
{
    const auto reply = m_replies.constFind(taskId);
    if (reply == m_replies.cend()) return false;
    m_cancelledTasks.insert(taskId);
    reply.value()->abort();
    return true;
}

void AiImageServiceAdapter::finishRequest(const QString& taskId, QNetworkReply* reply)
{
    QNetworkAccessManager* manager = m_managers.take(taskId);
    m_replies.remove(taskId);
    const int requestedCount = m_candidateCounts.take(taskId);
    const bool cancelled = m_cancelledTasks.remove(taskId) > 0;
    const bool oversized = m_oversizedTasks.remove(taskId) > 0;
    QByteArray response = m_responseBuffers.take(taskId);
    response.append(reply->readAll());
    const int statusCode = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString networkError = reply->errorString();
    const auto networkErrorCode = reply->error();
    reply->deleteLater();
    if (manager) manager->deleteLater();
    if (cancelled) {
        emit requestFailed(taskId, QStringLiteral("cancelled"), QStringLiteral("图片生成请求已取消。"));
        return;
    }
    if (oversized || response.size() > maximumResponseBytes) {
        emit requestFailed(taskId, QStringLiteral("response_too_large"),
                           QStringLiteral("图片服务响应超过 80 MiB，已拒绝保存。"));
        return;
    }
    if (networkErrorCode != QNetworkReply::NoError) {
        const QJsonObject root = QJsonDocument::fromJson(response).object();
        const QJsonObject error = root.value(QStringLiteral("error")).toObject();
        const QString code = error.value(QStringLiteral("code")).toString();
        const QString message = error.value(QStringLiteral("message")).toString();
        emit requestFailed(taskId, httpErrorCategory(statusCode, code),
            message.isEmpty() ? QStringLiteral("图片服务请求失败：%1").arg(networkError)
                              : QStringLiteral("图片服务请求失败：%1").arg(message.left(1200)));
        return;
    }
    QJsonParseError parseError;
    const QJsonDocument document = QJsonDocument::fromJson(response, &parseError);
    if (!document.isObject() || parseError.error != QJsonParseError::NoError) {
        emit requestFailed(taskId, QStringLiteral("malformed_response"),
                           QStringLiteral("图片服务返回的 JSON 无效。"));
        return;
    }
    const QJsonObject root = document.object();
    const QJsonArray data = root.value(QStringLiteral("data")).toArray();
    if (data.isEmpty() || data.size() > requestedCount || data.size() > 4) {
        emit requestFailed(taskId, QStringLiteral("malformed_response"),
                           QStringLiteral("图片服务没有返回有效候选，或返回数量超出请求范围。"));
        return;
    }
    QList<QByteArray> images;
    for (const QJsonValue& item : data) {
        const QJsonObject object = item.toObject();
        const QString encoded = object.value(QStringLiteral("b64_json")).toString();
        if (encoded.isEmpty()) {
            const QString explanation = object.contains(QStringLiteral("url"))
                ? QStringLiteral("当前图片协议仅接受 b64_json 响应；服务返回了 URL，候选未导入。")
                : QStringLiteral("图片服务返回项缺少 b64_json 图片数据。 ");
            emit requestFailed(taskId, QStringLiteral("unsupported_response"), explanation);
            return;
        }
        const QByteArray bytes = QByteArray::fromBase64(encoded.toLatin1(), QByteArray::AbortOnBase64DecodingErrors);
        if (bytes.isEmpty() || bytes.size() > maximumImageBytes || contentTypeFor(bytes).isEmpty()) {
            emit requestFailed(taskId, QStringLiteral("invalid_image"),
                               QStringLiteral("图片候选不是有效 PNG/JPEG，或单张超过 32 MiB。"));
            return;
        }
        images.append(bytes);
    }
    QVariantMap usage;
    const QJsonObject usageObject = root.value(QStringLiteral("usage")).toObject();
    for (auto it = usageObject.begin(); it != usageObject.end(); ++it) {
        if (it.key().size() > 80 || !it.value().isDouble()) continue;
        const double value = it.value().toDouble();
        if (!std::isfinite(value) || value < 0 || value > 1.0e12) continue;
        usage.insert(it.key(), value);
    }
    emit candidatesReady(taskId, images, usage);
}

QUrl AiImageServiceAdapter::imageUrl(const QString& endpoint, bool edit)
{
    QUrl url(endpoint.trimmed());
    QString path = url.path();
    while (path.endsWith(QLatin1Char('/'))) path.chop(1);
    const QString operation = edit ? QStringLiteral("images/edits")
                                   : QStringLiteral("images/generations");
    const bool generationsPath = path.endsWith(QStringLiteral("/images/generations"));
    const bool editsPath = path.endsWith(QStringLiteral("/images/edits"));
    if (!generationsPath && !editsPath) {
        path += QLatin1Char('/') + operation;
    } else if (edit && generationsPath) {
        path.chop(QStringLiteral("images/generations").size());
        path += QStringLiteral("images/edits");
    } else if (!edit && editsPath) {
        path.chop(QStringLiteral("images/edits").size());
        path += QStringLiteral("images/generations");
    }
    url.setPath(path);
    return url;
}

} // namespace sceneforge::ai
