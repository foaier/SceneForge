#pragma once

#include "aicredentialstore.h"
#include "aitextserviceadapter.h"

#include <QHash>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace sceneforge::project {
class ProjectController;
}

namespace sceneforge::ai {

class AiSettingsController;

class AiGenerationController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString preparedTaskId READ preparedTaskId NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)

public:
    AiGenerationController(project::ProjectController* projectController,
                           AiSettingsController* settingsController,
                           AiCredentialStore* credentialStore,
                           QObject* parent = nullptr);

    QString preparedTaskId() const;
    bool busy() const;
    QString errorMessage() const;
    QString statusMessage() const;

    Q_INVOKABLE QString prepareTask(const QString& operation,
                                    const QString& targetType,
                                    const QString& targetId,
                                    const QString& profileId,
                                    bool includeBrief,
                                    bool includeBible,
                                    bool includeScript,
                                    const QString& additionalInstruction,
                                    int candidateCount = 1,
                                    const QString& additionalContext = QString());
    Q_INVOKABLE bool updatePreparedRequest(const QString& taskId,
                                           const QString& systemInstruction,
                                           const QString& requestText);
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
    void onCompletion(const QString& networkTaskId,
                      const QStringList& candidates,
                      const QVariantMap& usage);
    void onFailure(const QString& networkTaskId,
                   const QString& category,
                   const QString& message);

    project::ProjectController* m_projectController = nullptr;
    AiSettingsController* m_settingsController = nullptr;
    AiCredentialStore* m_credentialStore = nullptr;
    AiTextServiceAdapter m_adapter;
    QString m_preparedTaskId;
    QString m_errorMessage;
    QString m_statusMessage;
    QHash<QString, QString> m_networkTasks;
};

} // namespace sceneforge::ai
