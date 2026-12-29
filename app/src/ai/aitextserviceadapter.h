#pragma once

#include "aiserviceprofile.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>

class QNetworkAccessManager;
class QNetworkReply;
class QUrl;

namespace sceneforge::ai {

class AiTextServiceAdapter final : public QObject {
    Q_OBJECT

public:
    explicit AiTextServiceAdapter(QObject* parent = nullptr);

    // 调用方须先展示本次发送范围并取得用户确认；此适配器不读取作品上下文。
    QString submit(const AiServiceProfile& profile,
                   const QString& secret,
                   const QString& systemInstruction,
                   const QString& userContent,
                   bool requireJsonObject,
                   int candidateCount = 1,
                   QString* errorMessage = nullptr);
    bool cancel(const QString& taskId);

signals:
    void completionReady(const QString& taskId,
                         const QString& text,
                         const QVariantMap& usage);
    void candidatesReady(const QString& taskId,
                         const QStringList& candidates,
                         const QVariantMap& usage);
    void requestFailed(const QString& taskId,
                       const QString& errorCategory,
                       const QString& errorMessage);

private:
    bool readResponse(const QString& taskId, QNetworkReply* reply);
    void finishRequest(const QString& taskId, QNetworkReply* reply);
    static QUrl completionUrl(const QString& endpoint);
    static QString httpErrorCategory(int statusCode, const QString& providerCode);

    QHash<QString, QNetworkAccessManager*> m_managers;
    QHash<QString, QNetworkReply*> m_replies;
    QHash<QString, QByteArray> m_responseBuffers;
    QHash<QString, QString> m_requestSecrets;
    QSet<QString> m_oversizedTasks;
    QSet<QString> m_cancelledTasks;
};

} // namespace sceneforge::ai
