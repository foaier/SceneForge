#pragma once

#include "aicredentialstore.h"
#include "aivideogenerationcontract.h"

#include <QHash>
#include <QObject>
#include <QSet>

#include <atomic>
#include <functional>
#include <memory>

namespace sceneforge::project { class ProjectController; }
class QThread;
namespace sceneforge::ai {

class AiSettingsController;

// 准备并运行经用户确认的视频生成任务；服务适配器在工作线程中执行。
class AiVideoGenerationController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString preparedTaskId READ preparedTaskId NOTIFY stateChanged)
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)
    Q_PROPERTY(QString errorMessage READ errorMessage NOTIFY stateChanged)
    Q_PROPERTY(QString statusMessage READ statusMessage NOTIFY stateChanged)
    Q_PROPERTY(QVariantMap preflight READ preflight NOTIFY stateChanged)

public:
    using AdapterFactory = std::function<std::shared_ptr<AiVideoServiceAdapter>(
        const AiServiceProfile&)>;

    AiVideoGenerationController(project::ProjectController* projectController,
                                 AiSettingsController* settingsController,
                                 AiCredentialStore* credentialStore,
                                 AdapterFactory adapterFactory = {},
                                 QObject* parent = nullptr);
    ~AiVideoGenerationController() override;

    QString preparedTaskId() const;
    bool busy() const;
    QString errorMessage() const;
    QString statusMessage() const;
    QVariantMap preflight() const;
    Q_INVOKABLE QString summarizeContextSources(const QVariantList& sources) const;

    Q_INVOKABLE QVariantMap prepareTask(const QString& shotId,
                                        const QString& profileId,
                                        const QVariantMap& inputs);
    Q_INVOKABLE QVariantMap prepareBatch(const QString& sceneId,
                                         const QString& profileId,
                                         const QVariantMap& commonInputs,
                                         const QVariantMap& shotOverrides,
                                         bool storyboardConfirmed);
    Q_INVOKABLE bool updatePreparedPrompt(const QString& taskId, const QString& prompt);
    Q_INVOKABLE bool submitPreparedTask(const QString& taskId);
    Q_INVOKABLE bool submitPreparedBatch(const QString& batchTaskId);
    Q_INVOKABLE bool cancelTask(const QString& taskId);
    Q_INVOKABLE bool cancelBatch(const QString& batchTaskId);
    Q_INVOKABLE QString prepareRetry(const QString& taskId);
    Q_INVOKABLE bool videoTaskAdapterAvailable(const QString& taskId) const;

signals:
    void stateChanged();
    void progressChanged(const QString& taskId, double progress, const QString& status);

private:
    QVariantMap buildPreparedTask(const QString& shotId, const QString& profileId,
                                  const QVariantMap& inputs);
    void dispatchNextBatchChild(const QString& batchTaskId);
    QVariantMap findProfile(const QString& profileId) const;
    void finishTask(const QString& taskId, bool success, const QString& category,
                    const QString& message,
                    const QList<AiVideoCandidatePayload>& candidates = {});
    void cleanWorker(const QString& taskId);
    void refreshBatchStatusForChild(const QString& childTaskId);
    void setError(const QString& message);
    void setStatus(const QString& message);

    project::ProjectController* m_projectController = nullptr;
    AiSettingsController* m_settingsController = nullptr;
    AiCredentialStore* m_credentialStore = nullptr;
    AdapterFactory m_adapterFactory;
    QString m_preparedTaskId;
    QString m_errorMessage;
    QString m_statusMessage;
    QVariantMap m_preflight;
    QHash<QString, QThread*> m_workers;
    QHash<QString, std::shared_ptr<std::atomic_bool>> m_cancelFlags;
    QHash<QString, QStringList> m_batchQueues;
    QHash<QString, QString> m_activeBatchChildren;
};

} // namespace sceneforge::ai
