#pragma once
#include "audiosignalcheckjob.h"
#include <QObject>
#include <QThread>
#include <QTimer>
#include <memory>

namespace sceneforge::project { class ProjectController; }
namespace sceneforge::media {
class AudioSignalCheckController final : public QObject {
    Q_OBJECT
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString message READ message NOTIFY changed)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    Q_PROPERTY(QVariantMap report READ report NOTIFY changed)
    Q_PROPERTY(QVariantMap selection READ selection NOTIFY changed)
public:
    explicit AudioSignalCheckController(project::ProjectController* projects, QObject* parent = nullptr);
    ~AudioSignalCheckController() override;
    bool busy() const { return m_thread != nullptr; }
    QString message() const { return m_message; }
    int progress() const { return m_progress; }
    QVariantMap report() const { return m_report; }
    QVariantMap selection() const { return m_baseline.value("candidate").toMap(); }
    Q_INVOKABLE bool prepare(const QString& kind, const QString& ownerId, const QString& candidateId);
    Q_INVOKABLE bool start();
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void reset();
signals:
    void changed();
private:
    QVariantMap context() const;
    void contextChanged();
    void finish();
    project::ProjectController* m_projects;
    QString m_kind, m_ownerId, m_candidateId, m_message;
    QVariantMap m_baseline, m_report;
    QThread* m_thread = nullptr;
    QTimer m_timeout;
    std::shared_ptr<std::atomic_bool> m_cancelled;
    std::shared_ptr<SignalAnalysisResult> m_result;
    int m_progress = 0;
    bool m_invalidated = false, m_timedOut = false;
};
}
