#pragma once

#include "aicredentialstore.h"
#include "aiimageserviceadapter.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QVariantMap>

namespace sceneforge::project {
class ProjectController;
}

namespace sceneforge::ai {

class AiSettingsController;

// 管理图片生成请求、发送确认、任务状态和候选落盘，不承担界面展示。
class AiImageGenerationController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString preparedTaskId READ preparedTaskId NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)

public:
    AiImageGenerationController(project::ProjectController* projectController,
                                AiSettingsController* settingsController,
                                AiCredentialStore* credentialStore,
                                QObject* parent = nullptr);

    QString preparedTaskId() const;
    bool busy() const;
    QString errorMessage() const;
    QString statusMessage() const;

    Q_INVOKABLE QString prepareTask(const QString& referenceId,
                                    const QString& prompt,
                                    const QString& profileId,
                                    const QString& size,
                                    int candidateCount,
                                    const QVariantMap& contextOptions);
    Q_INVOKABLE bool updatePreparedPrompt(const QString& taskId, const QString& prompt);
    Q_INVOKABLE bool submitPreparedTask(const QString& taskId);
    Q_INVOKABLE bool cancelTask(const QString& taskId);
    Q_INVOKABLE QString prepareRetry(const QString& taskId);
    Q_INVOKABLE void clearError();

signals:
    void stateChanged();

private:
    QVariantMap findProfile(const QString& profileId) const;
    void setError(const QString& message);
    void setStatus(const QString& message);
    void onCandidatesReady(const QString& networkTaskId,
                           const QList<QByteArray>& images,
                           const QVariantMap& usage);
    void onFailure(const QString& networkTaskId,
                   const QString& category,
                   const QString& message);

    project::ProjectController* m_projectController = nullptr;
    AiSettingsController* m_settingsController = nullptr;
    AiCredentialStore* m_credentialStore = nullptr;
    AiImageServiceAdapter m_adapter;
    QString m_preparedTaskId;
    QString m_errorMessage;
    QString m_statusMessage;
    QHash<QString, QString> m_networkTasks;
    QHash<QString, QString> m_networkSecrets;
};

} // namespace sceneforge::ai
