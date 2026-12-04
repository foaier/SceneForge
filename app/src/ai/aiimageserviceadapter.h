#pragma once

#include "aiserviceprofile.h"

#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QVariantMap>

class QNetworkAccessManager;
class QNetworkReply;
class QUrl;

namespace sceneforge::ai {

// OpenAI 兼容图片接口适配层；只返回解码后的图片字节，不接触作品数据或保存策略。
class AiImageServiceAdapter final : public QObject {
    Q_OBJECT

public:
    explicit AiImageServiceAdapter(QObject* parent = nullptr);

    QString submit(const AiServiceProfile& profile,
                   const QString& secret,
                   const QString& prompt,
                   const QString& size,
                   int candidateCount,
                   const QList<QByteArray>& referenceImages,
                   QString* errorMessage = nullptr);
    bool cancel(const QString& taskId);

signals:
    void candidatesReady(const QString& taskId,
                         const QList<QByteArray>& images,
                         const QVariantMap& usage);
    void requestFailed(const QString& taskId,
                       const QString& errorCategory,
                       const QString& errorMessage);

private:
    void finishRequest(const QString& taskId, QNetworkReply* reply);
    static QUrl imageUrl(const QString& endpoint, bool edit);

    QHash<QString, QNetworkAccessManager*> m_managers;
    QHash<QString, QNetworkReply*> m_replies;
    QHash<QString, int> m_candidateCounts;
    QHash<QString, QByteArray> m_responseBuffers;
    QSet<QString> m_cancelledTasks;
    QSet<QString> m_oversizedTasks;
};

} // namespace sceneforge::ai
